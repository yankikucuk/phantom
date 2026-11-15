#include "engine/render/spriteSheet.h"

#include "engine/platform/parallel.h"
#include "engine/render/blockTexture.h"

#include <stdio.h>
#include <string.h>

enum {
    PATH_CAPACITY = 512,
    ERROR_CAPACITY = 512,
};

static const char* const VIEW_FOLDERS[] = {"front", "isometric"};

static bool fileExists(const char* path) {
    FILE* file = fopen(path, "rb");
    if (file != NULL) {
        fclose(file);
    }
    return file != NULL;
}

/* Tells whether the page of the layer at the scale was packed into the folder. */
static bool pageExists(const char* folder, const char* layer, uint32_t page, uint32_t scale) {
    char name[64];
    char path[PATH_CAPACITY + 64];
    spritePageFileName(layer, page, scale, name, sizeof name);
    snprintf(path, sizeof path, "%s/%s", folder, name);
    return fileExists(path);
}

/*
 * The layers of a page in the order in which they are loaded. The colours
 * and masks are needed; the lighting layers are optional, and a sheet
 * without them is lit flat.
 */
enum {
    LAYER_COLOR,
    LAYER_MASK,
    LAYER_NORMAL,
    LAYER_EMISSIVE,
    PAGE_LAYERS,
};

static const char* const LAYER_NAMES[PAGE_LAYERS] = {"color", "mask", "normal", "emissive"};

/*
 * One layer of one page as it is read from its files. Decoding a page's
 * PNG file takes most of the time of loading a sheet, so the layers of a
 * page are read on several cores at once (platformRunInParallel), each
 * into its own PageLayer, and uploaded afterwards on the main thread,
 * which alone may touch the graphics device. A layer holds its BC7 blocks
 * when the graphics card takes BC7 and phantomPack wrote blocks of the
 * page's size beside its PNG file, and else its PNG image.
 */
typedef struct PageLayer {
    BlockTexture blocks;
    GraphicsImage image;
    uint32_t width;
    uint32_t height;
    /* Whether the layer is to be read at all, and whether its blocks may stand in for the PNG. */
    bool wanted;
    bool blocksUsable;
    /* Whether the blocks or the image hold what was read. */
    bool hasBlocks;
    bool hasImage;
    char path[PATH_CAPACITY + 64];
} PageLayer;

/*
 * Reads the page's BC7 blocks from the .bc7z file beside its PNG file. It
 * returns false when there is none or its size is not the page's, and the
 * PNG file is read instead.
 */
static bool readBlocks(PageLayer* layer) {
    char path[PATH_CAPACITY + 64];
    size_t length = strlen(layer->path);
    if (length < 4 || length + 2 >= sizeof path) {
        return false;
    }
    snprintf(path, sizeof path, "%.*s.bc7z", (int)(length - 4), layer->path);
    if (!blockTextureRead(path, &layer->blocks)) {
        return false;
    }
    if (layer->blocks.width != layer->width || layer->blocks.height != layer->height) {
        blockTextureRelease(&layer->blocks);
        return false;
    }
    return true;
}

/* Reads one layer of the context's page from its files; a job of platformRunInParallel. */
static void readLayer(void* context, uint32_t index) {
    PageLayer* layer = (PageLayer*)context + index;
    if (!layer->wanted) {
        return;
    }
    layer->hasBlocks = layer->blocksUsable && readBlocks(layer);
    layer->hasImage = !layer->hasBlocks && graphicsLoadImage(layer->path, &layer->image);
}

/* Uploads the image of a layer read from its PNG file, when it has the size of the page. */
static GraphicsTexture* uploadImage(Platform* platform, const PageLayer* layer) {
    if ((uint32_t)layer->image.width != layer->width ||
        (uint32_t)layer->image.height != layer->height) {
        fprintf(stderr, "phantom: %s does not have the size that its index gives\n", layer->path);
        return NULL;
    }
    return graphicsCreateTexture(platform, &layer->image);
}

/*
 * Uploads what was read of a layer and frees it. Blocks that the graphics
 * card refuses after all give way to the PNG file, which is then read here.
 */
static GraphicsTexture* uploadLayer(Platform* platform, PageLayer* layer) {
    GraphicsTexture* texture = NULL;
    if (layer->hasBlocks) {
        texture =
            graphicsCreateBc7Texture(platform, layer->width, layer->height, layer->blocks.blocks);
        blockTextureRelease(&layer->blocks);
        layer->hasImage = texture == NULL && graphicsLoadImage(layer->path, &layer->image);
    }
    if (layer->hasImage) {
        texture = uploadImage(platform, layer);
        graphicsFreeImage(&layer->image);
    }
    return texture;
}

/* Names the files of every layer of a page at a scale and tells which layers are to be read. */
static void prepareLayers(Platform* platform, const char* folder, uint32_t page, uint32_t scale,
                          uint32_t width, uint32_t height, PageLayer layers[PAGE_LAYERS]) {
    bool blocksUsable = graphicsSupportsBc7(platform);
    for (uint32_t layer = 0; layer < PAGE_LAYERS; layer++) {
        char name[64];
        spritePageFileName(LAYER_NAMES[layer], page, scale, name, sizeof name);
        layers[layer] = (PageLayer){.width = width, .height = height, .blocksUsable = blocksUsable};
        snprintf(layers[layer].path, sizeof layers[layer].path, "%s/%s", folder, name);
        bool optional = layer == LAYER_NORMAL || layer == LAYER_EMISSIVE;
        layers[layer].wanted = !optional || pageExists(folder, LAYER_NAMES[layer], page, scale);
    }
}

/* Loads every layer of one page at one scale level into the sheet's tables. */
static bool loadPage(SpriteSheet* sheet, Platform* platform, const char* folder, uint32_t level,
                     uint32_t page) {
    const SpriteIndex* index = &sheet->index;
    uint32_t ratio = index->scales[0] / index->scales[level];
    PageLayer layers[PAGE_LAYERS];
    prepareLayers(platform, folder, page, index->scales[level], index->pageWidths[page] / ratio,
                  index->pageHeights[page] / ratio, layers);
    platformRunInParallel(readLayer, layers, PAGE_LAYERS);
    /* Every layer is uploaded or freed, also when a needed one failed. */
    sheet->colors[level][page] = uploadLayer(platform, &layers[LAYER_COLOR]);
    sheet->masks[level][page] = uploadLayer(platform, &layers[LAYER_MASK]);
    sheet->normals[level][page] = uploadLayer(platform, &layers[LAYER_NORMAL]);
    sheet->emissions[level][page] = uploadLayer(platform, &layers[LAYER_EMISSIVE]);
    return sheet->colors[level][page] != NULL && sheet->masks[level][page] != NULL;
}

static bool loadPages(SpriteSheet* sheet, Platform* platform, const char* folder) {
    for (uint32_t level = 0; level < sheet->index.scaleCount; level++) {
        for (uint32_t page = 0; page < sheet->index.pageCount; page++) {
            if (!loadPage(sheet, platform, folder, level, page)) {
                return false;
            }
        }
    }
    return true;
}

bool spriteSheetLoad(SpriteSheet* sheet, Platform* platform, const char* gameFolder,
                     const ViewDefinition* view) {
    *sheet = (SpriteSheet){0};
    char folder[PATH_CAPACITY];
    char indexPath[PATH_CAPACITY + 16];
    snprintf(folder, sizeof folder, "%s/sprites/%s", gameFolder, VIEW_FOLDERS[view->projection]);
    snprintf(indexPath, sizeof indexPath, "%s/index.lua", folder);
    if (!fileExists(indexPath)) {
        return true;
    }
    char error[ERROR_CAPACITY];
    if (!spriteIndexLoad(folder, &sheet->index, error, sizeof error)) {
        fprintf(stderr, "phantom: %s\n", error);
        return false;
    }
    const SpriteIndex* index = &sheet->index;
    if (index->projection != view->projection || index->pitchDegrees != view->pitchDegrees ||
        index->pixelsPerCell != view->pixelsPerCell) {
        fprintf(stderr,
                "phantom: the sprites in %s were rendered for another view; run phantomArt "
                "render and pack again, until then placeholders are drawn\n",
                folder);
        spriteIndexRelease(&sheet->index);
        return true;
    }
    if (!loadPages(sheet, platform, folder)) {
        spriteSheetRelease(sheet, platform);
        return false;
    }
    sheet->loaded = true;
    return true;
}

void spriteSheetRelease(SpriteSheet* sheet, Platform* platform) {
    for (uint32_t level = 0; level < SPRITE_INDEX_MAX_SCALES; level++) {
        for (uint32_t page = 0; page < SPRITE_INDEX_MAX_PAGES; page++) {
            graphicsDestroyTexture(platform, sheet->colors[level][page]);
            graphicsDestroyTexture(platform, sheet->masks[level][page]);
            graphicsDestroyTexture(platform, sheet->normals[level][page]);
            graphicsDestroyTexture(platform, sheet->emissions[level][page]);
        }
    }
    spriteIndexRelease(&sheet->index);
    *sheet = (SpriteSheet){0};
}

uint32_t spriteSheetPickLevel(const SpriteSheet* sheet, float pixelScale) {
    uint32_t level = 0;
    for (uint32_t candidate = 1; candidate < sheet->index.scaleCount; candidate++) {
        if ((float)sheet->index.scales[candidate] >= pixelScale) {
            level = candidate;
        }
    }
    return level;
}
