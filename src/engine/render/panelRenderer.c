#include "engine/render/panelRenderer.h"

#include <stdio.h>
#include <stdlib.h>

enum {
    ERROR_CAPACITY = 512,
};

/* The second colour of the batch, which only masks that mark a player's colour use. */
static const Color WHITE = {255, 255, 255, 255};

struct PanelRenderer {
    Platform* platform;
    Fonts* fonts;
    /*
     * The glyph atlas on the graphics card, a single channel of coverage
     * that the text shader draws, which exists once the fonts were rasterised.
     */
    GraphicsTexture* glyphs;
    /* A white pixel for boxes, and a mask that marks nothing for everything this draws. */
    GraphicsTexture* white;
    GraphicsTexture* blankMask;
};

/* Uploads a texture of one pixel of the colour. */
static GraphicsTexture* createPixel(Platform* platform, uint8_t red, uint8_t green, uint8_t blue,
                                    uint8_t alpha) {
    uint8_t pixel[4] = {red, green, blue, alpha};
    GraphicsImage image = {pixel, 1, 1};
    return graphicsCreateTexture(platform, &image);
}

PanelRenderer* panelRendererCreate(Platform* platform, const FontDefinition fonts[FONT_ROLE_COUNT],
                                   const ContentFolders* content) {
    PanelRenderer* panels = calloc(1, sizeof *panels);
    if (panels == NULL) {
        return NULL;
    }
    panels->platform = platform;
    char error[ERROR_CAPACITY];
    panels->fonts = fontsLoad(fonts, content, error, sizeof error);
    if (panels->fonts == NULL) {
        fprintf(stderr, "phantom: %s\n", error);
        panelRendererDestroy(panels);
        return NULL;
    }
    if (!fontsAvailable(panels->fonts)) {
        fprintf(stderr, "phantom: the game names no fonts, so no text is drawn\n");
    }
    panels->white = createPixel(platform, 255, 255, 255, 255);
    panels->blankMask = createPixel(platform, 0, 0, 0, 0);
    if (panels->white == NULL || panels->blankMask == NULL) {
        panelRendererDestroy(panels);
        return NULL;
    }
    return panels;
}

void panelRendererDestroy(PanelRenderer* panels) {
    if (panels == NULL) {
        return;
    }
    graphicsDestroyTexture(panels->platform, panels->glyphs);
    graphicsDestroyTexture(panels->platform, panels->white);
    graphicsDestroyTexture(panels->platform, panels->blankMask);
    fontsDestroy(panels->fonts);
    free(panels);
}

const Fonts* panelRendererFonts(const PanelRenderer* panels) {
    return panels->fonts;
}

void panelRendererRequest(PanelRenderer* panels, FontRole role, uint32_t size) {
    if (fontsAvailable(panels->fonts)) {
        fontsRequest(panels->fonts, role, size);
    }
}

void panelRendererPrepare(PanelRenderer* panels, const RenderPanel* panel, float density) {
    if (!fontsAvailable(panels->fonts)) {
        return;
    }
    for (uint32_t number = 0; panel != NULL && number < panel->count; number++) {
        const PanelItem* item = &panel->items[number];
        if (item->kind == PANEL_TEXT) {
            fontsRequestText(panels->fonts, (FontRole)item->font, item->fontSize, item->text);
        }
    }
    if (!fontsNeedBake(panels->fonts, density) || !fontsBake(panels->fonts, density)) {
        return;
    }
    graphicsDestroyTexture(panels->platform, panels->glyphs);
    panels->glyphs = graphicsCreateCoverageTexture(panels->platform, fontsAtlas(panels->fonts));
}

bool panelRendererCanWrite(const PanelRenderer* panels) {
    return panels->glyphs != NULL;
}

/* Adds one quad per visible glyph of the text, unless the glyph atlas is not ready. */
static void drawText(const PanelRenderer* panels, SpriteBatch* batch, const PanelItem* item) {
    if (panels->glyphs == NULL) {
        return;
    }
    FontRole role = (FontRole)item->font;
    float baseline = item->top + fontsAscent(panels->fonts, role, item->fontSize);
    FontQuad quads[PANEL_TEXT_CAPACITY];
    uint32_t count = fontsLayout(panels->fonts, role, item->fontSize, item->text, item->left,
                                 baseline, quads, PANEL_TEXT_CAPACITY);
    spriteBatchUseCoverage(batch, panels->glyphs);
    for (uint32_t index = 0; index < count; index++) {
        const FontQuad* quad = &quads[index];
        AtlasRegion region = {quad->atlasLeft, quad->atlasTop, quad->atlasRight, quad->atlasBottom};
        spriteBatchAddRectangle(batch, quad->left, quad->top, quad->right - quad->left,
                                quad->bottom - quad->top, region, item->color, WHITE);
    }
}

bool panelRendererDrawItem(const PanelRenderer* panels, SpriteBatch* batch, const PanelItem* item) {
    AtlasRegion whole = {0.0F, 0.0F, 1.0F, 1.0F};
    switch (item->kind) {
    case PANEL_BOX:
        spriteBatchUseTextures(batch, panels->white, panels->blankMask);
        spriteBatchAddRectangle(batch, item->left, item->top, item->width, item->height, whole,
                                item->color, WHITE);
        return true;
    case PANEL_TEXT:
        drawText(panels, batch, item);
        return true;
    case PANEL_IMAGE:
        /* The image is its own mask, which the white owner's colour leaves as it is. */
        if (item->texture != NULL) {
            spriteBatchUseTextures(batch, item->texture, item->texture);
            spriteBatchAddRectangle(batch, item->left, item->top, item->width, item->height, whole,
                                    item->color, WHITE);
        }
        return true;
    case PANEL_VIDEO:
        if (item->video != NULL) {
            spriteBatchUseVideo(batch, item->video);
            spriteBatchAddRectangle(batch, item->left, item->top, item->width, item->height, whole,
                                    item->color, WHITE);
        }
        return true;
    default:
        return false;
    }
}
