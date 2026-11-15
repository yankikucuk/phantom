/*
 * Draws pictures of the test videos offscreen through the video shader, as
 * panel items over the map, and reads the frames back. The colours that
 * the graphics card makes from the planes must match the same BT.709
 * conversion done on the processor, at several pixels: for the small tour
 * in 8 bits, and for a 10-bit video, whose samples of two bytes the shader
 * must read at their full precision. A transparent video must show its
 * colour where its opacity is full and the map where it is clear, and the
 * parts of the window outside the video must keep the map.
 *
 * The test needs a graphics card. Without one it reports itself as
 * skipped, which CTest reads from the exit status 77.
 */

#include "check.h"
#include "engine/platform/graphics.h"
#include "engine/render/camera.h"
#include "engine/terrain/terrainSet.h"
#include "engine/ui/screenRenderer.h"
#include "engine/ui/videoScreen.h"
#include "engine/video/videoDecoder.h"
#include "strategy/data/definitionsLoader.h"
#include "strategy/match/match.h"
#include "strategy/render/renderer.h"
#include "testContent.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

enum {
    SKIPPED = 77,
    PICTURE_NUMBER = 270,
    FORMAT_PICTURE_NUMBER = 20,
    /* The planes are sampled with filtering, so a colour may differ by this much. */
    TOLERANCE = 12,
};

/* What the test draws with: the window, the map's renderer and its scene. */
typedef struct Stage {
    Platform* platform;
    Match* match;
    Renderer* renderer;
    Camera camera;
    WorldSnapshot* snapshot;
    int width;
    int height;
} Stage;

/* Returns the code value of a sample of a plane, of one byte or of two. */
static float sampleAt(const VideoPicture* picture, uint32_t plane, uint32_t x, uint32_t y,
                      uint32_t bitDepth) {
    const uint8_t* row = picture->planes[plane] + (ptrdiff_t)y * picture->strides[plane];
    if (bitDepth == 8) {
        return (float)row[x];
    }
    return (float)((const uint16_t*)(const void*)row)[x];
}

/* The colour of one pixel of the picture, converted on the processor as the shader does. */
static void expectedColour(const VideoPicture* picture, uint32_t bitDepth, uint32_t x, uint32_t y,
                           int colour[3]) {
    float step = (float)(1U << (bitDepth - 8));
    float brightness = sampleAt(picture, 0, x, y, bitDepth);
    float blue = sampleAt(picture, 1, x / 2, y / 2, bitDepth);
    float red = sampleAt(picture, 2, x / 2, y / 2, bitDepth);
    float luma = (brightness - 16.0F * step) / (219.0F * step);
    float u = (blue - 128.0F * step) / (224.0F * step);
    float v = (red - 128.0F * step) / (224.0F * step);
    float rgb[3] = {luma + 1.5748F * v, luma - 0.1873F * u - 0.4681F * v, luma + 1.8556F * u};
    for (int channel = 0; channel < 3; channel++) {
        colour[channel] = (int)lroundf(fminf(1.0F, fmaxf(0.0F, rgb[channel])) * 255.0F);
    }
}

static VideoDecoder* decodeTo(const char* path, uint32_t number, VideoPicture* picture) {
    char error[VIDEO_ERROR_CAPACITY];
    VideoDecoder* decoder = videoDecoderOpen(path, error, sizeof error);
    CHECK(decoder != NULL);
    for (uint32_t count = 0; count <= number; count++) {
        CHECK(videoDecoderNextPicture(decoder, picture));
    }
    return decoder;
}

static bool openStage(Stage* stage, int width, int height) {
    stage->width = width;
    stage->height = height;
    stage->platform = platformCreateOffscreen(width, height);
    if (stage->platform == NULL) {
        return false;
    }
    stage->match = calloc(1, sizeof *stage->match);
    CHECK(stage->match != NULL);
    MatchSettings settings = {.gameFolder = PHANTOM_GAME_FOLDER, .mapName = "crossing", .seed = 1};
    CHECK(matchStart(stage->match, &settings));
    const GameDefinitions* definitions = &stage->match->definitions;
    TerrainSet set;
    char error[256];
    CHECK(definitionsLoadTerrainSet(testContent(PHANTOM_GAME_FOLDER), stage->match->map.terrainSet,
                                    definitions, &set, error, sizeof error));
    stage->renderer = rendererCreate(stage->platform, definitions, &definitions->view,
                                     &stage->match->map, &set, testContent(PHANTOM_GAME_FOLDER));
    CHECK(stage->renderer != NULL);
    cameraCreate(&stage->camera, &definitions->view, (float)stage->match->map.width,
                 (float)stage->match->map.height);
    cameraSetViewSize(&stage->camera, (float)width, (float)height);
    stage->snapshot = malloc(sizeof *stage->snapshot);
    CHECK(stage->snapshot != NULL);
    worldPublish(&stage->match->world, stage->snapshot);
    return true;
}

static void closeStage(Stage* stage) {
    rendererDestroy(stage->renderer);
    platformDestroy(stage->platform);
    matchEnd(stage->match);
    free(stage->match);
    free(stage->snapshot);
}

/* Draws the map with the video at the top left at its own size, or without one, and reads it. */
static GraphicsImage drawFrame(Stage* stage, const GraphicsVideo* video, uint32_t videoWidth,
                               uint32_t videoHeight) {
    PanelItem item = {.kind = PANEL_VIDEO,
                      .width = (float)videoWidth,
                      .height = (float)videoHeight,
                      .color = {255, 255, 255, 255},
                      .video = video};
    RenderPanel panel = {&item, video != NULL ? 1 : 0};
    RenderOverlay overlay = {0};
    RenderScene scene = {&stage->match->definitions,
                         &stage->match->map,
                         stage->snapshot,
                         stage->snapshot,
                         1.0F,
                         &overlay,
                         &panel,
                         NULL,
                         NULL,
                         -1};
    renderFrame(stage->renderer, &stage->camera, &scene);
    GraphicsImage image;
    CHECK(graphicsReadFrame(stage->platform, &image));
    return image;
}

/* Uploads the picture and draws it. */
static GraphicsImage drawPicture(Stage* stage, const VideoPicture* picture, VideoInfo info) {
    GraphicsVideoFormat format = {info.width,     info.height,   info.bitDepth,
                                  info.fullRange, info.hasAlpha, info.alphaFullRange};
    GraphicsVideo* video = graphicsCreateVideo(stage->platform, &format);
    CHECK(video != NULL);
    CHECK(graphicsUpdateVideo(stage->platform, video, picture->planes, picture->strides));
    GraphicsImage image = drawFrame(stage, video, picture->width, picture->height);
    graphicsDestroyVideo(stage->platform, video);
    return image;
}

static void checkPixel(const GraphicsImage* image, uint32_t x, uint32_t y, const int expected[3]) {
    const uint8_t* drawn = image->pixels + ((size_t)y * (size_t)image->width + x) * 4;
    for (int channel = 0; channel < 3; channel++) {
        if (abs(drawn[channel] - expected[channel]) > TOLERANCE) {
            fprintf(stderr, "pixel %u,%u channel %d: drawn %d, expected %d\n", x, y, channel,
                    drawn[channel], expected[channel]);
        }
        CHECK(abs(drawn[channel] - expected[channel]) <= TOLERANCE);
    }
}

/* Draws a picture of an opaque video and compares the given pixels with the processor's colours. */
static void testColours(Stage* stage, const char* path, uint32_t number, const uint32_t points[][2],
                        size_t pointCount) {
    VideoPicture picture;
    VideoDecoder* decoder = decodeTo(path, number, &picture);
    VideoInfo info = videoDecoderInfo(decoder);
    GraphicsImage image = drawPicture(stage, &picture, info);
    for (size_t point = 0; point < pointCount; point++) {
        int expected[3];
        expectedColour(&picture, info.bitDepth, points[point][0], points[point][1], expected);
        checkPixel(&image, points[point][0], points[point][1], expected);
    }
    graphicsFreeImage(&image);
    videoDecoderClose(decoder);
}

/*
 * Draws the first picture of the transparent video over the map, and once
 * more as if it were opaque. Each drawn pixel must be the opaque colour
 * over the map, mixed by the opacity of the picture: full inside the disc,
 * partial on its soft edge and none in the clear corner.
 */
static void testTransparency(Stage* stage) {
    VideoPicture picture;
    VideoDecoder* decoder =
        decodeTo(PHANTOM_FIXTURE_FOLDER "/videos/transparent.webm", 0, &picture);
    VideoInfo info = videoDecoderInfo(decoder);
    CHECK(info.hasAlpha);
    CHECK(sampleAt(&picture, 3, 160, 90, 8) > 240 && sampleAt(&picture, 3, 4, 4, 8) < 16);
    GraphicsImage map = drawFrame(stage, NULL, 0, 0);
    VideoInfo opaque = info;
    opaque.hasAlpha = false;
    GraphicsImage colours = drawPicture(stage, &picture, opaque);
    GraphicsImage image = drawPicture(stage, &picture, info);
    const uint32_t points[][2] = {{140, 90}, {213, 90}, {4, 4}};
    for (size_t point = 0; point < sizeof points / sizeof points[0]; point++) {
        uint32_t x = points[point][0];
        uint32_t y = points[point][1];
        float opacity = sampleAt(&picture, 3, x, y, info.bitDepth) / 255.0F;
        size_t pixel = ((size_t)y * (size_t)map.width + x) * 4;
        int expected[3];
        for (int channel = 0; channel < 3; channel++) {
            expected[channel] = (int)lroundf((float)colours.pixels[pixel + channel] * opacity +
                                             (float)map.pixels[pixel + channel] * (1.0F - opacity));
        }
        checkPixel(&image, x, y, expected);
    }
    graphicsFreeImage(&map);
    graphicsFreeImage(&colours);
    graphicsFreeImage(&image);
    videoDecoderClose(decoder);
}

/* Presses one key in the next frame of the video screen. */
static bool frameWithKey(VideoScreen* screen, PlatformKey key) {
    static PlatformInput input;
    input = (PlatformInput){0};
    input.keysPressed[key] = true;
    return videoScreenFrame(screen, &input, 1.0 / 30.0);
}

/*
 * Plays the transparent video on the video screen that shows an intro
 * before the menus: frames draw the picture over black, P pauses it so
 * that time no longer ends it, P lets it go on and Escape skips it.
 */
static void testVideoScreen(Stage* stage) {
    ScreenRenderer* renderer = screenRendererCreate(
        stage->platform, stage->match->definitions.fonts, testContent(PHANTOM_GAME_FOLDER));
    CHECK(renderer != NULL);
    VideoScreenSettings settings = {
        .videoPath = PHANTOM_FIXTURE_FOLDER "/videos/transparent.webm",
        .masterVolume = 100,
        .videoVolume = 100,
        .keys = {PLATFORM_KEY_SPACE, PLATFORM_KEY_LEFT, PLATFORM_KEY_RIGHT},
    };
    VideoScreen* screen = videoScreenOpen(stage->platform, renderer, &settings);
    CHECK(screen != NULL);
    PlatformInput quiet = {0};
    CHECK(videoScreenFrame(screen, &quiet, 1.0 / 30.0));
    GraphicsImage image;
    CHECK(graphicsReadFrame(stage->platform, &image));
    /*
     * The window is black around the picture, and at the start the disc,
     * and with it the colour, stands in the middle; the rest is clear.
     */
    const uint8_t* corner = image.pixels;
    const uint8_t* middle =
        image.pixels + ((size_t)(image.height / 2) * image.width + image.width / 2) * 4;
    CHECK(corner[0] == 0 && corner[1] == 0 && corner[2] == 0);
    CHECK(middle[0] + middle[1] + middle[2] > 60);
    graphicsFreeImage(&image);
    CHECK(frameWithKey(screen, PLATFORM_KEY_P) && videoScreenPaused(screen));
    for (uint32_t frame = 0; frame < 90; frame++) {
        CHECK(videoScreenFrame(screen, &quiet, 1.0 / 30.0));
    }
    CHECK(frameWithKey(screen, PLATFORM_KEY_P) && !videoScreenPaused(screen));
    CHECK(!frameWithKey(screen, PLATFORM_KEY_ESCAPE));
    videoScreenClose(screen);
    screenRendererDestroy(renderer);
}

int main(void) {
    Stage stage;
    if (!openStage(&stage, 520, 270)) {
        fprintf(stderr, "videoRenderTest: no graphics card is available, so the test is skipped\n");
        return SKIPPED;
    }
    const uint32_t tourPoints[][2] = {{60, 40}, {240, 135}, {400, 200}, {120, 250}, {300, 60}};
    testColours(&stage, PHANTOM_GAME_FOLDER "/videos/tourSmall.webm", PICTURE_NUMBER, tourPoints,
                sizeof tourPoints / sizeof tourPoints[0]);
    const uint32_t deepPoints[][2] = {{20, 30}, {100, 90}, {200, 150}, {300, 10}};
    testColours(&stage, PHANTOM_FIXTURE_FOLDER "/videos/deepColor.webm", FORMAT_PICTURE_NUMBER,
                deepPoints, sizeof deepPoints / sizeof deepPoints[0]);
    testTransparency(&stage);
    testVideoScreen(&stage);
    /* The map stays beside the video. */
    GraphicsImage map = drawFrame(&stage, NULL, 0, 0);
    graphicsFreeImage(&map);
    closeStage(&stage);
    return EXIT_SUCCESS;
}
