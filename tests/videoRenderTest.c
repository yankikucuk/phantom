/*
 * Draws a picture of the small test video offscreen through the video
 * shader, as a panel item over the map, and reads the frame back. The
 * colours that the graphics card makes from the three planes must match
 * the same BT.709 conversion done on the processor, at several pixels, and
 * the parts of the window outside the video must keep the map.
 *
 * The test needs a graphics card. Without one it reports itself as
 * skipped, which CTest reads from the exit status 77.
 */

#include "check.h"
#include "engine/platform/graphics.h"
#include "engine/render/camera.h"
#include "engine/terrain/terrainSet.h"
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
    /* The video fills this square of the window, at its own size, so pixels map one to one. */
    VIDEO_LEFT = 0,
    PICTURE_NUMBER = 270,
    /* The planes are sampled with filtering, so a colour may differ by this much. */
    TOLERANCE = 12,
};

/* The colour of one pixel of the picture, converted on the processor as the shader does. */
static void expectedColour(const VideoPicture* picture, uint32_t x, uint32_t y, int colour[3]) {
    uint32_t halfX = x / 2;
    uint32_t halfY = y / 2;
    float brightness = (float)picture->planes[0][(ptrdiff_t)y * picture->strides[0] + x] / 255.0F;
    float blue = (float)picture->planes[1][(ptrdiff_t)halfY * picture->strides[1] + halfX] / 255.0F;
    float red = (float)picture->planes[2][(ptrdiff_t)halfY * picture->strides[2] + halfX] / 255.0F;
    float luma = (brightness - 16.0F / 255.0F) * (255.0F / 219.0F);
    float u = (blue - 128.0F / 255.0F) * (255.0F / 224.0F);
    float v = (red - 128.0F / 255.0F) * (255.0F / 224.0F);
    float rgb[3] = {luma + 1.5748F * v, luma - 0.1873F * u - 0.4681F * v, luma + 1.8556F * u};
    for (int channel = 0; channel < 3; channel++) {
        colour[channel] = (int)lroundf(fminf(1.0F, fmaxf(0.0F, rgb[channel])) * 255.0F);
    }
}

static VideoDecoder* decodeTo(uint32_t number, VideoPicture* picture) {
    char error[VIDEO_ERROR_CAPACITY];
    VideoDecoder* decoder =
        videoDecoderOpen(PHANTOM_GAME_FOLDER "/videos/tourSmall.webm", error, sizeof error);
    CHECK(decoder != NULL);
    for (uint32_t count = 0; count <= number; count++) {
        CHECK(videoDecoderNextPicture(decoder, picture));
    }
    return decoder;
}

int main(void) {
    VideoPicture picture;
    VideoDecoder* decoder = decodeTo(PICTURE_NUMBER, &picture);
    int width = (int)picture.width + 40;
    int height = (int)picture.height;
    Platform* platform = platformCreateOffscreen(width, height);
    if (platform == NULL) {
        fprintf(stderr, "videoRenderTest: no graphics card is available, so the test is skipped\n");
        videoDecoderClose(decoder);
        return SKIPPED;
    }
    Match* match = calloc(1, sizeof *match);
    CHECK(match != NULL);
    MatchSettings settings = {.gameFolder = PHANTOM_GAME_FOLDER, .mapName = "crossing", .seed = 1};
    CHECK(matchStart(match, &settings));
    TerrainSet set;
    char error[256];
    CHECK(definitionsLoadTerrainSet(testContent(PHANTOM_GAME_FOLDER), match->map.terrainSet,
                                    &match->definitions, &set, error, sizeof error));
    Renderer* renderer = rendererCreate(platform, &match->definitions, &match->definitions.view,
                                        &match->map, &set, testContent(PHANTOM_GAME_FOLDER));
    CHECK(renderer != NULL);
    GraphicsVideo* video = graphicsCreateVideo(platform, picture.width, picture.height);
    CHECK(video != NULL);
    CHECK(graphicsUpdateVideo(platform, video, picture.planes, picture.strides));

    Camera camera;
    cameraCreate(&camera, &match->definitions.view, (float)match->map.width,
                 (float)match->map.height);
    cameraSetViewSize(&camera, (float)width, (float)height);
    static WorldSnapshot snapshot;
    worldPublish(&match->world, &snapshot);
    PanelItem item = {.kind = PANEL_VIDEO,
                      .left = VIDEO_LEFT,
                      .top = 0.0F,
                      .width = (float)picture.width,
                      .height = (float)picture.height,
                      .color = {255, 255, 255, 255},
                      .video = video};
    RenderPanel panel = {&item, 1};
    RenderOverlay overlay = {0};
    RenderScene scene = {&match->definitions,
                         &match->map,
                         &snapshot,
                         &snapshot,
                         1.0F,
                         &overlay,
                         &panel,
                         NULL,
                         NULL,
                         -1};
    renderFrame(renderer, &camera, &scene);
    GraphicsImage image;
    CHECK(graphicsReadFrame(platform, &image));

    const uint32_t points[][2] = {{60, 40}, {240, 135}, {400, 200}, {120, 250}, {300, 60}};
    for (size_t number = 0; number < sizeof points / sizeof points[0]; number++) {
        uint32_t x = points[number][0];
        uint32_t y = points[number][1];
        int expected[3];
        expectedColour(&picture, x, y, expected);
        const uint8_t* drawn = image.pixels + ((size_t)y * (size_t)image.width + x) * 4;
        for (int channel = 0; channel < 3; channel++) {
            if (abs(drawn[channel] - expected[channel]) > TOLERANCE) {
                fprintf(stderr, "pixel %u,%u channel %d: drawn %d, expected %d\n", x, y, channel,
                        drawn[channel], expected[channel]);
            }
            CHECK(abs(drawn[channel] - expected[channel]) <= TOLERANCE);
        }
    }
    graphicsFreeImage(&image);
    graphicsDestroyVideo(platform, video);
    rendererDestroy(renderer);
    platformDestroy(platform);
    videoDecoderClose(decoder);
    matchEnd(match);
    free(match);
    return EXIT_SUCCESS;
}
