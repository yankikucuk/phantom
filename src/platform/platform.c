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
 * The engine draws each frame into an image in main memory, and the
 * platform uploads that image to a texture and blits it onto the window.
 * Uploading and blitting are both built into SDL_GPU, so the platform
 * needs no shader of its own until the sprite renderer arrives.
 */
struct Platform {
    SDL_Window* window;
    SDL_GPUDevice* device;
    SDL_GPUTexture* image;
    SDL_GPUTransferBuffer* imageUpload;
    int imageWidth;
    int imageHeight;
};

enum {
    BYTES_PER_PIXEL = 4,
};

static void printSdlError(const char* action) {
    fprintf(stderr, "phantom: %s failed: %s\n", action, SDL_GetError());
}

static void releaseImage(Platform* platform) {
    SDL_ReleaseGPUTransferBuffer(platform->device, platform->imageUpload);
    SDL_ReleaseGPUTexture(platform->device, platform->image);
    platform->imageUpload = NULL;
    platform->image = NULL;
    platform->imageWidth = 0;
    platform->imageHeight = 0;
}

/* Creates the texture and the upload buffer for images of the given size. */
static bool prepareImage(Platform* platform, int width, int height) {
    if (platform->image != NULL && platform->imageWidth == width &&
        platform->imageHeight == height) {
        return true;
    }
    releaseImage(platform);
    SDL_GPUTextureCreateInfo textureInfo = {
        .type = SDL_GPU_TEXTURETYPE_2D,
        .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
        .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER,
        .width = (Uint32)width,
        .height = (Uint32)height,
        .layer_count_or_depth = 1,
        .num_levels = 1,
    };
    platform->image = SDL_CreateGPUTexture(platform->device, &textureInfo);
    SDL_GPUTransferBufferCreateInfo bufferInfo = {
        .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
        .size = (Uint32)(width * height * BYTES_PER_PIXEL),
    };
    platform->imageUpload = SDL_CreateGPUTransferBuffer(platform->device, &bufferInfo);
    if (platform->image == NULL || platform->imageUpload == NULL) {
        printSdlError("creating the frame image");
        releaseImage(platform);
        return false;
    }
    platform->imageWidth = width;
    platform->imageHeight = height;
    return true;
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
    return platform;
}

void platformDestroy(Platform* platform) {
    if (platform->device != NULL) {
        releaseImage(platform);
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

static void readKeys(PlatformInput* input) {
    const bool* keys = SDL_GetKeyboardState(NULL);
    input->keys[PLATFORM_KEY_LEFT] = keys[SDL_SCANCODE_LEFT];
    input->keys[PLATFORM_KEY_RIGHT] = keys[SDL_SCANCODE_RIGHT];
    input->keys[PLATFORM_KEY_UP] = keys[SDL_SCANCODE_UP];
    input->keys[PLATFORM_KEY_DOWN] = keys[SDL_SCANCODE_DOWN];
    input->keys[PLATFORM_KEY_SHIFT] = keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT];
}

static void handleEvent(const SDL_Event* event, PlatformInput* input) {
    switch (event->type) {
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        input->leftPressed |= event->button.button == SDL_BUTTON_LEFT;
        input->rightPressed |= event->button.button == SDL_BUTTON_RIGHT;
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        input->leftReleased |= event->button.button == SDL_BUTTON_LEFT;
        break;
    default:
        break;
    }
}

bool platformPollEvents(Platform* platform, PlatformInput* input) {
    input->leftPressed = false;
    input->leftReleased = false;
    input->rightPressed = false;
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_QUIT) {
            return false;
        }
        handleEvent(&event, input);
    }
    SDL_MouseButtonFlags buttons = SDL_GetMouseState(&input->mouseX, &input->mouseY);
    input->leftDown = (buttons & SDL_BUTTON_LMASK) != 0;
    input->mouseInWindow = SDL_GetMouseFocus() == platform->window;
    readKeys(input);
    return true;
}

uint64_t platformNanoseconds(void) {
    return SDL_GetTicksNS();
}

void platformWindowSize(const Platform* platform, int* width, int* height) {
    if (!SDL_GetWindowSize(platform->window, width, height)) {
        *width = 0;
        *height = 0;
    }
}

static void uploadImage(Platform* platform, SDL_GPUCommandBuffer* commands, const uint8_t* pixels) {
    size_t size = (size_t)platform->imageWidth * (size_t)platform->imageHeight * BYTES_PER_PIXEL;
    void* mapped = SDL_MapGPUTransferBuffer(platform->device, platform->imageUpload, true);
    if (mapped == NULL) {
        return;
    }
    SDL_memcpy(mapped, pixels, size);
    SDL_UnmapGPUTransferBuffer(platform->device, platform->imageUpload);
    SDL_GPUCopyPass* copyPass = SDL_BeginGPUCopyPass(commands);
    SDL_GPUTextureTransferInfo source = {.transfer_buffer = platform->imageUpload};
    SDL_GPUTextureRegion destination = {
        .texture = platform->image,
        .w = (Uint32)platform->imageWidth,
        .h = (Uint32)platform->imageHeight,
        .d = 1,
    };
    SDL_UploadToGPUTexture(copyPass, &source, &destination, true);
    SDL_EndGPUCopyPass(copyPass);
}

void platformPresentImage(Platform* platform, const uint8_t* pixels, int width, int height) {
    if (width <= 0 || height <= 0 || !prepareImage(platform, width, height)) {
        return;
    }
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
        uploadImage(platform, commands, pixels);
        SDL_GPUBlitInfo blit = {
            .source = {.texture = platform->image,
                       .w = (Uint32)platform->imageWidth,
                       .h = (Uint32)platform->imageHeight},
            .destination = {.texture = target, .w = targetWidth, .h = targetHeight},
            .load_op = SDL_GPU_LOADOP_DONT_CARE,
            .filter = SDL_GPU_FILTER_LINEAR,
        };
        SDL_BlitGPUTexture(commands, &blit);
    }
    SDL_SubmitGPUCommandBuffer(commands);
}
