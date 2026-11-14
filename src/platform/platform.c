#include "platform/platform.h"

#include <SDL3/SDL.h>

/*
 * The engine keeps its own main function in src/main.c, so SDL's header is
 * included only for SDL_SetMainReady and must not provide a main itself.
 */
#define SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>

#include <stdio.h>
#include <stdlib.h>

/*
 * Rectangles are drawn without shaders: the colour of every rectangle is
 * written into one texel of a small strip texture, and that texel is then
 * blitted, stretched, onto the rectangle. Clearing and blitting are both
 * built into SDL_GPU, so the platform needs no shader of its own yet.
 */
struct Platform {
    SDL_Window* window;
    SDL_GPUDevice* device;
    SDL_GPUTexture* colorStrip;
    SDL_GPUTransferBuffer* colorUpload;
};

enum {
    BYTES_PER_TEXEL = 4,
};

static void printSdlError(const char* action) {
    fprintf(stderr, "phantom: %s failed: %s\n", action, SDL_GetError());
}

/* Creates the strip texture and the buffer that uploads its colours. */
static bool createColorStrip(Platform* platform) {
    SDL_GPUTextureCreateInfo textureInfo = {
        .type = SDL_GPU_TEXTURETYPE_2D,
        .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
        .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER,
        .width = PLATFORM_MAX_RECTANGLES,
        .height = 1,
        .layer_count_or_depth = 1,
        .num_levels = 1,
    };
    platform->colorStrip = SDL_CreateGPUTexture(platform->device, &textureInfo);
    SDL_GPUTransferBufferCreateInfo bufferInfo = {
        .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
        .size = PLATFORM_MAX_RECTANGLES * BYTES_PER_TEXEL,
    };
    platform->colorUpload = SDL_CreateGPUTransferBuffer(platform->device, &bufferInfo);
    return platform->colorStrip != NULL && platform->colorUpload != NULL;
}

Platform* platformCreate(const char* title, int width, int height) {
    /* The engine has its own main function, so SDL is told it may start. */
    SDL_SetMainReady();
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        printSdlError("SDL_Init");
        return NULL;
    }
    Platform* platform = calloc(1, sizeof *platform);
    if (platform == NULL) {
        SDL_Quit();
        return NULL;
    }
    platform->window = SDL_CreateWindow(title, width, height, SDL_WINDOW_RESIZABLE);
    if (platform->window == NULL) {
        printSdlError("SDL_CreateWindow");
        platformDestroy(platform);
        return NULL;
    }
    /* Each format is the one native to a backend: Vulkan, Direct3D 12 and Metal. */
    SDL_GPUShaderFormat formats =
        SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXIL | SDL_GPU_SHADERFORMAT_MSL;
    platform->device = SDL_CreateGPUDevice(formats, false, NULL);
    if (platform->device == NULL) {
        printSdlError("SDL_CreateGPUDevice");
        platformDestroy(platform);
        return NULL;
    }
    if (!SDL_ClaimWindowForGPUDevice(platform->device, platform->window)) {
        printSdlError("SDL_ClaimWindowForGPUDevice");
        platformDestroy(platform);
        return NULL;
    }
    if (!createColorStrip(platform)) {
        printSdlError("creating the colour strip");
        platformDestroy(platform);
        return NULL;
    }
    return platform;
}

void platformDestroy(Platform* platform) {
    if (platform->device != NULL) {
        SDL_ReleaseGPUTransferBuffer(platform->device, platform->colorUpload);
        SDL_ReleaseGPUTexture(platform->device, platform->colorStrip);
        if (platform->window != NULL) {
            SDL_ReleaseWindowFromGPUDevice(platform->device, platform->window);
        }
        SDL_DestroyGPUDevice(platform->device);
    }
    if (platform->window != NULL) {
        SDL_DestroyWindow(platform->window);
    }
    free(platform);
    SDL_Quit();
}

bool platformPollEvents(Platform* platform) {
    (void)platform;
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_QUIT) {
            return false;
        }
    }
    return true;
}

uint64_t platformNanoseconds(void) {
    return SDL_GetTicksNS();
}

void platformDrawableSize(const Platform* platform, int* width, int* height) {
    if (!SDL_GetWindowSizeInPixels(platform->window, width, height)) {
        *width = 0;
        *height = 0;
    }
}

static Uint8 colorChannelByte(float channel) {
    float clamped = SDL_clamp(channel, 0.0F, 1.0F);
    return (Uint8)(clamped * 255.0F + 0.5F);
}

/* Copies the colours of this frame's rectangles into the strip texture. */
static void uploadColors(Platform* platform, SDL_GPUCommandBuffer* commands,
                         const PlatformRectangle* rectangles, uint32_t count) {
    Uint8* texels = SDL_MapGPUTransferBuffer(platform->device, platform->colorUpload, true);
    if (texels == NULL) {
        return;
    }
    for (uint32_t index = 0; index < count; index++) {
        PlatformColor color = rectangles[index].color;
        Uint8* texel = texels + (size_t)index * BYTES_PER_TEXEL;
        texel[0] = colorChannelByte(color.red);
        texel[1] = colorChannelByte(color.green);
        texel[2] = colorChannelByte(color.blue);
        texel[3] = colorChannelByte(color.alpha);
    }
    SDL_UnmapGPUTransferBuffer(platform->device, platform->colorUpload);
    SDL_GPUCopyPass* copyPass = SDL_BeginGPUCopyPass(commands);
    SDL_GPUTextureTransferInfo source = {.transfer_buffer = platform->colorUpload};
    SDL_GPUTextureRegion destination = {
        .texture = platform->colorStrip, .w = count, .h = 1, .d = 1};
    SDL_UploadToGPUTexture(copyPass, &source, &destination, true);
    SDL_EndGPUCopyPass(copyPass);
}

static void clearTarget(SDL_GPUCommandBuffer* commands, SDL_GPUTexture* target,
                        PlatformColor color) {
    SDL_GPUColorTargetInfo targetInfo = {
        .texture = target,
        .clear_color = {color.red, color.green, color.blue, color.alpha},
        .load_op = SDL_GPU_LOADOP_CLEAR,
        .store_op = SDL_GPU_STOREOP_STORE,
    };
    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(commands, &targetInfo, 1, NULL);
    SDL_EndGPURenderPass(pass);
}

/*
 * Blits one texel of the strip onto a rectangle. The rectangle is clipped
 * to the target first, because blit regions cannot leave the texture.
 */
static void fillRectangle(SDL_GPUCommandBuffer* commands, SDL_GPUTexture* colorStrip,
                          uint32_t colorIndex, SDL_GPUTexture* target, Uint32 targetWidth,
                          Uint32 targetHeight, PlatformRectangle rectangle) {
    float left = SDL_clamp(rectangle.x, 0.0F, (float)targetWidth);
    float top = SDL_clamp(rectangle.y, 0.0F, (float)targetHeight);
    float right = SDL_clamp(rectangle.x + rectangle.width, 0.0F, (float)targetWidth);
    float bottom = SDL_clamp(rectangle.y + rectangle.height, 0.0F, (float)targetHeight);
    if (right - left < 1.0F || bottom - top < 1.0F) {
        return;
    }
    SDL_GPUBlitInfo blit = {
        .source = {.texture = colorStrip, .x = colorIndex, .w = 1, .h = 1},
        .destination =
            {
                .texture = target,
                .x = (Uint32)left,
                .y = (Uint32)top,
                .w = (Uint32)(right - left),
                .h = (Uint32)(bottom - top),
            },
        .load_op = SDL_GPU_LOADOP_LOAD,
        .filter = SDL_GPU_FILTER_NEAREST,
    };
    SDL_BlitGPUTexture(commands, &blit);
}

void platformPresent(Platform* platform, PlatformColor clearColor,
                     const PlatformRectangle* rectangles, uint32_t rectangleCount) {
    SDL_GPUCommandBuffer* commands = SDL_AcquireGPUCommandBuffer(platform->device);
    if (commands == NULL) {
        printSdlError("SDL_AcquireGPUCommandBuffer");
        return;
    }
    SDL_GPUTexture* target = NULL;
    Uint32 targetWidth = 0;
    Uint32 targetHeight = 0;
    if (!SDL_WaitAndAcquireGPUSwapchainTexture(commands, platform->window, &target, &targetWidth,
                                               &targetHeight)) {
        printSdlError("SDL_WaitAndAcquireGPUSwapchainTexture");
        SDL_CancelGPUCommandBuffer(commands);
        return;
    }
    /* There is no target while the window is minimised. */
    if (target != NULL) {
        uint32_t count = SDL_min(rectangleCount, (uint32_t)PLATFORM_MAX_RECTANGLES);
        if (count > 0) {
            uploadColors(platform, commands, rectangles, count);
        }
        clearTarget(commands, target, clearColor);
        for (uint32_t index = 0; index < count; index++) {
            fillRectangle(commands, platform->colorStrip, index, target, targetWidth, targetHeight,
                          rectangles[index]);
        }
    }
    SDL_SubmitGPUCommandBuffer(commands);
}
