#include "engine/ui/videoPanel.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* A panel video is this wide, and its frame keeps this distance from the map's edges. */
static const float CORNER_WIDTH = 320.0F;
static const float CORNER_GAP = 12.0F;
static const float FRAME = 3.0F;
/* Subtitles break into lines no wider than this share of the window, and at most this many. */
static const float SUBTITLE_SHARE = 0.8F;
enum {
    SUBTITLE_LINES_CAPACITY = 3,
};
static const uint32_t SUBTITLE_LINES = SUBTITLE_LINES_CAPACITY;
static const float BAND_PADDING = 8.0F;

static const Color BLACK = {0, 0, 0, 255};
static const Color FRAME_COLOR = {14, 15, 18, 230};
static const Color BAND = {0, 0, 0, 160};
static const Color SUBTITLE_TEXT = {245, 245, 240, 255};
static const Color WHITE_TINT = {255, 255, 255, 255};
static const Color PAUSE_SIGN = {245, 245, 240, 220};
/* The sign of a paused cut-scene: two bars this tall, this wide and this far apart and inside. */
static const float PAUSE_HEIGHT = 36.0F;
static const float PAUSE_BAR = 11.0F;
static const float PAUSE_GAP = 10.0F;
static const float PAUSE_MARGIN = 28.0F;

static void addPicture(PanelList* panel, const InterfaceVideo* video, PanelBox area) {
    if (video->picture == NULL) {
        return;
    }
    PanelItem item = {.kind = PANEL_VIDEO,
                      .left = area.left,
                      .top = area.top,
                      .width = area.width,
                      .height = area.height,
                      .color = WHITE_TINT,
                      .video = video->picture};
    panelAddItem(panel, item);
}

/*
 * Adds the subtitle as centred lines over a dark band, with the bottom of
 * the band at the given height, and returns the band's height.
 */
static float addSubtitle(PanelList* panel, const Fonts* fonts, const char* subtitle, float centreX,
                         float bottom, float width) {
    if (subtitle == NULL || fonts == NULL) {
        return 0.0F;
    }
    uint32_t size = fontsSize(fonts, FONT_ROLE_TEXT);
    FontLine lines[SUBTITLE_LINES_CAPACITY];
    uint32_t count = fontsWrap(fonts, FONT_ROLE_TEXT, size, subtitle, width, lines, SUBTITLE_LINES);
    count = count < SUBTITLE_LINES ? count : SUBTITLE_LINES;
    float lineHeight = panelLineHeight(fonts, FONT_ROLE_TEXT, size);
    float widest = 0.0F;
    for (uint32_t line = 0; line < count; line++) {
        widest = fmaxf(widest, lines[line].width);
    }
    float height = lineHeight * (float)count + 2.0F * BAND_PADDING;
    float top = bottom - height;
    panelAddBox(
        panel,
        panelBox(centreX - widest / 2.0F - BAND_PADDING, top, widest + 2.0F * BAND_PADDING, height),
        BAND);
    for (uint32_t line = 0; line < count; line++) {
        char text[PANEL_TEXT_CAPACITY];
        size_t length = lines[line].length < sizeof text - 1 ? lines[line].length : sizeof text - 1;
        memcpy(text, subtitle + lines[line].start, length);
        text[length] = '\0';
        panelAddText(panel, FONT_ROLE_TEXT, size, text, centreX - lines[line].width / 2.0F,
                     top + BAND_PADDING + lineHeight * (float)line, SUBTITLE_TEXT);
    }
    return height;
}

void videoPanelDescribeCutscene(PanelList* panel, const Fonts* fonts, float windowWidth,
                                float windowHeight, const InterfaceVideo* video) {
    panelAddBox(panel, panelBox(0.0F, 0.0F, windowWidth, windowHeight), BLACK);
    float scale = 1.0F;
    if (video->width > 0 && video->height > 0) {
        scale = fminf(windowWidth / (float)video->width, windowHeight / (float)video->height);
    }
    float width = (float)video->width * scale;
    float height = (float)video->height * scale;
    float left = (windowWidth - width) / 2.0F;
    float top = (windowHeight - height) / 2.0F;
    addPicture(panel, video, panelBox(left, top, width, height));
    if (video->paused) {
        float signLeft = left + PAUSE_MARGIN;
        float signTop = top + PAUSE_MARGIN;
        panelAddBox(panel, panelBox(signLeft, signTop, PAUSE_BAR, PAUSE_HEIGHT), PAUSE_SIGN);
        panelAddBox(panel,
                    panelBox(signLeft + PAUSE_BAR + PAUSE_GAP, signTop, PAUSE_BAR, PAUSE_HEIGHT),
                    PAUSE_SIGN);
    }
    addSubtitle(panel, fonts, video->subtitle, windowWidth / 2.0F, windowHeight * 0.92F,
                windowWidth * SUBTITLE_SHARE);
}

void videoPanelDescribeCorner(PanelList* panel, const Fonts* fonts, float mapWidth,
                              const InterfaceVideo* video) {
    float width = CORNER_WIDTH;
    float height = video->width > 0 ? width * (float)video->height / (float)video->width : 0.0F;
    float left = mapWidth - CORNER_GAP - width;
    if (!video->transparent) {
        panelAddBox(
            panel,
            panelBox(left - FRAME, CORNER_GAP - FRAME, width + 2.0F * FRAME, height + 2.0F * FRAME),
            FRAME_COLOR);
    }
    addPicture(panel, video, panelBox(left, CORNER_GAP, width, height));
    float subtitleWidth = width + 80.0F;
    if (video->subtitle != NULL && fonts != NULL) {
        /* The subtitle hangs below the frame, so its band's bottom follows from its lines. */
        uint32_t size = fontsSize(fonts, FONT_ROLE_TEXT);
        uint32_t lines =
            fontsWrap(fonts, FONT_ROLE_TEXT, size, video->subtitle, subtitleWidth, NULL, 0);
        lines = lines < SUBTITLE_LINES ? lines : SUBTITLE_LINES;
        float bandHeight =
            panelLineHeight(fonts, FONT_ROLE_TEXT, size) * (float)lines + 2.0F * BAND_PADDING;
        float bottom = CORNER_GAP + height + FRAME + 4.0F + bandHeight;
        addSubtitle(panel, fonts, video->subtitle, left + width / 2.0F, bottom, subtitleWidth);
    }
}
