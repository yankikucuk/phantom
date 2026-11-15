#pragma once

#include <SDL3/SDL.h>

#include <stdbool.h>
#include <stdint.h>

/*
 * The state of the platform layer, shared by platform.c, which owns the
 * window, input and the clock, graphics.c, which owns the pipelines and
 * draws the frames, and the other files of the layer, which report SDL's
 * errors through it. This header is internal to src/engine/platform, so
 * SDL stays invisible to the rest of the engine.
 */
/*
 * The open file dialog of fileDialog.c. Its answer is one of
 * PlatformDialogAnswer; the lock guards the answer and the path, which
 * SDL's callback may write from another thread.
 */
typedef struct PlatformDialog {
    SDL_Mutex* lock;
    int answer;
    char path[1024];
    char filterName[64];
    char pattern[32];
    SDL_DialogFileFilter filter;
} PlatformDialog;

struct Platform {
    /* The window is NULL when the platform draws into an offscreen image. */
    SDL_Window* window;
    SDL_GPUDevice* device;
    /* The pipelines draw into targets of this format. */
    SDL_GPUTextureFormat targetFormat;
    SDL_GPUTexture* offscreenTarget;
    SDL_GPUTransferBuffer* offscreenDownload;
    uint32_t offscreenWidth;
    uint32_t offscreenHeight;
    /*
     * The fence of the last offscreen frame, or NULL. No swapchain holds
     * offscreen frames back, so the next frame waits for this one; without
     * the wait a slow device, such as a driver that draws on the
     * processor, falls ever further behind and its queued frames use up
     * the memory (docs/decisions/tenthMilestoneLinuxGpu.md).
     */
    SDL_GPUFence* offscreenFrameFence;
    SDL_GPUGraphicsPipeline* spritePipeline;
    SDL_GPUGraphicsPipeline* terrainPipeline;
    SDL_GPUGraphicsPipeline* videoPipeline;
    /* Draws the glyphs of a single-channel atlas, whose coverage is their alpha. */
    SDL_GPUGraphicsPipeline* textPipeline;
    /*
     * The shadows of a frame are drawn into the shadow mask first, keeping
     * the strongest shadow on each pixel, and the mask is then laid over
     * the picture once. The mask has the size of the last target.
     */
    SDL_GPUGraphicsPipeline* shadowPipeline;
    SDL_GPUTexture* shadowMask;
    uint32_t shadowMaskWidth;
    uint32_t shadowMaskHeight;
    /* Whether the mask holds the shadows of the frame being drawn. */
    bool shadowMaskReady;
    SDL_GPUSampler* spriteSampler;
    SDL_GPUSampler* materialSampler;
    SDL_GPUSampler* weightSampler;
    /*
     * The layers that a lit run without its own normals or glow samples:
     * one pixel facing the viewer and one that gives off no light.
     */
    struct GraphicsTexture* flatNormals;
    struct GraphicsTexture* noGlow;
    /* The quads of a frame go through these buffers, which grow when a frame needs more. */
    SDL_GPUBuffer* quadVertices;
    SDL_GPUBuffer* quadIndices;
    SDL_GPUTransferBuffer* quadUpload;
    uint32_t quadCapacity;
    PlatformDialog dialog;
};

/* Creates the pipelines, samplers and buffers once the device exists. */
bool graphicsStart(struct Platform* platform);

/* Releases what graphicsStart created. */
void graphicsStop(struct Platform* platform);

/* Prints the action that failed together with SDL's reason. */
void platformPrintError(const char* action);
