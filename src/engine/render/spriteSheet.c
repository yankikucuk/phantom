#include "engine/render/spriteSheet.h"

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
 * Loads the page's BC7 blocks from the .bc7z file beside its PNG file,
 * when the graphics card takes BC7 and phantomPack wrote one of the page's
 * size; otherwise it returns NULL and the PNG file is loaded instead.
 */
static GraphicsTexture* loadCompressedPage(Platform* platform, const char* pngPath, uint32_t width,
                                           uint32_t height) {
    char path[PATH_CAPACITY + 64];
    size_t length = strlen(pngPath);
    if (length < 4 || length + 2 >= sizeof path || !graphicsSupportsBc7(platform)) {
        return NULL;
    }
    snprintf(path, sizeof path, "%.*s.bc7z", (int)(length - 4), pngPath);
    BlockTexture blocks;
    if (!blockTextureRead(path, &blocks)) {
        return NULL;
    }
    GraphicsTexture* texture = NULL;
    if (blocks.width == width && blocks.height == height) {
        texture = graphicsCreateBc7Texture(platform, width, height, blocks.blocks);
    }
    blockTextureRelease(&blocks);
    return texture;
}

/* Loads one page of one layer at one scale and uploads it. */
static GraphicsTexture* loadPage(Platform* platform, const char* folder, const char* layer,
                                 uint32_t page, uint32_t scale, uint32_t width, uint32_t height) {
    char name[64];
    char path[PATH_CAPACITY + 64];
    spritePageFileName(layer, page, scale, name, sizeof name);
    snprintf(path, sizeof path, "%s/%s", folder, name);
    GraphicsTexture* compressed = loadCompressedPage(platform, path, width, height);
    if (compressed != NULL) {
        return compressed;
    }
    GraphicsImage image;
    if (!graphicsLoadImage(path, &image)) {
        return NULL;
    }
    GraphicsTexture* texture = NULL;
    if ((uint32_t)image.width == width && (uint32_t)image.height == height) {
        texture = graphicsCreateTexture(platform, &image);
    } else {
        fprintf(stderr, "phantom: %s does not have the size that its index gives\n", path);
    }
    graphicsFreeImage(&image);
    return texture;
}

static bool loadPages(SpriteSheet* sheet, Platform* platform, const char* folder) {
    const SpriteIndex* index = &sheet->index;
    for (uint32_t level = 0; level < index->scaleCount; level++) {
        uint32_t ratio = index->scales[0] / index->scales[level];
        for (uint32_t page = 0; page < index->pageCount; page++) {
            uint32_t width = index->pageWidths[page] / ratio;
            uint32_t height = index->pageHeights[page] / ratio;
            uint32_t scale = index->scales[level];
            sheet->colors[level][page] =
                loadPage(platform, folder, "color", page, scale, width, height);
            sheet->masks[level][page] =
                loadPage(platform, folder, "mask", page, scale, width, height);
            if (sheet->colors[level][page] == NULL || sheet->masks[level][page] == NULL) {
                return false;
            }
            /* The lighting layers are optional: a sheet without them is lit flat. */
            if (pageExists(folder, "normal", page, scale)) {
                sheet->normals[level][page] =
                    loadPage(platform, folder, "normal", page, scale, width, height);
            }
            if (pageExists(folder, "emissive", page, scale)) {
                sheet->emissions[level][page] =
                    loadPage(platform, folder, "emissive", page, scale, width, height);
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
