#include "platform/platform.h"

#include "platform/platformState.h"

/*
 * The engine keeps its own main function in src/main.c, so SDL's header is
 * included only for SDL_SetMainReady and must not provide a main itself.
 */
#define SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>

#include <stdio.h>
#include <stdlib.h>

/* Each format is the one native to a backend: Vulkan, Direct3D 12 and Metal. */
static const SDL_GPUShaderFormat SHADER_FORMATS =
    SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXIL | SDL_GPU_SHADERFORMAT_MSL;

/* An offscreen frame reads back with four bytes per pixel: red, green, blue and alpha. */
static const Uint32 OFFSCREEN_BYTES_PER_PIXEL = 4;

void platformPrintError(const char* action) {
    fprintf(stderr, "phantom: %s failed: %s\n", action, SDL_GetError());
}

Platform* platformCreate(const char* title, int width, int height) {
    /* The engine has its own main function, so SDL is told it may start. */
    SDL_SetMainReady();
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        platformPrintError("SDL_Init");
        return NULL;
    }
    Platform* platform = calloc(1, sizeof *platform);
    if (platform == NULL) {
        SDL_Quit();
        return NULL;
    }
    platform->window = SDL_CreateWindow(title, width, height, SDL_WINDOW_RESIZABLE);
    if (platform->window == NULL) {
        platformPrintError("SDL_CreateWindow");
        platformDestroy(platform);
        return NULL;
    }
    platform->device = SDL_CreateGPUDevice(SHADER_FORMATS, false, NULL);
    if (platform->device == NULL) {
        platformPrintError("SDL_CreateGPUDevice");
        platformDestroy(platform);
        return NULL;
    }
    if (!SDL_ClaimWindowForGPUDevice(platform->device, platform->window)) {
        platformPrintError("SDL_ClaimWindowForGPUDevice");
        platformDestroy(platform);
        return NULL;
    }
    platform->targetFormat = SDL_GetGPUSwapchainTextureFormat(platform->device, platform->window);
    if (!graphicsStart(platform)) {
        platformDestroy(platform);
        return NULL;
    }
    return platform;
}

/* Creates the image that an offscreen platform draws into, and the buffer that reads it back. */
static bool createOffscreenTarget(Platform* platform, int width, int height) {
    SDL_GPUTextureCreateInfo textureInfo = {
        .type = SDL_GPU_TEXTURETYPE_2D,
        .format = platform->targetFormat,
        .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET,
        .width = (Uint32)width,
        .height = (Uint32)height,
        .layer_count_or_depth = 1,
        .num_levels = 1,
    };
    platform->offscreenTarget = SDL_CreateGPUTexture(platform->device, &textureInfo);
    SDL_GPUTransferBufferCreateInfo bufferInfo = {
        .usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD,
        .size = (Uint32)width * (Uint32)height * OFFSCREEN_BYTES_PER_PIXEL,
    };
    platform->offscreenDownload = SDL_CreateGPUTransferBuffer(platform->device, &bufferInfo);
    platform->offscreenWidth = (uint32_t)width;
    platform->offscreenHeight = (uint32_t)height;
    return platform->offscreenTarget != NULL && platform->offscreenDownload != NULL;
}

Platform* platformCreateOffscreen(int width, int height) {
    SDL_SetMainReady();
    /* SDL chooses the GPU backend through the video subsystem, even when no window opens. */
    if (width <= 0 || height <= 0 || !SDL_Init(SDL_INIT_VIDEO)) {
        platformPrintError("SDL_Init");
        return NULL;
    }
    Platform* platform = calloc(1, sizeof *platform);
    if (platform == NULL) {
        SDL_Quit();
        return NULL;
    }
    /* The offscreen image has a fixed format, so a frame reads back as rows of RGBA bytes. */
    platform->targetFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    platform->device = SDL_CreateGPUDevice(SHADER_FORMATS, false, NULL);
    if (platform->device == NULL || !createOffscreenTarget(platform, width, height) ||
        !graphicsStart(platform)) {
        platformPrintError("creating the offscreen GPU device");
        platformDestroy(platform);
        return NULL;
    }
    return platform;
}

void platformDestroy(Platform* platform) {
    if (platform->device != NULL) {
        graphicsStop(platform);
        SDL_ReleaseGPUTransferBuffer(platform->device, platform->offscreenDownload);
        SDL_ReleaseGPUTexture(platform->device, platform->offscreenTarget);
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
    input->keys[PLATFORM_KEY_ESCAPE] = keys[SDL_SCANCODE_ESCAPE];
    input->keys[PLATFORM_KEY_F5] = keys[SDL_SCANCODE_F5];
    input->keys[PLATFORM_KEY_F9] = keys[SDL_SCANCODE_F9];
    input->keys[PLATFORM_KEY_SPACE] = keys[SDL_SCANCODE_SPACE];
}

/* The scan codes of the keys, in the order of PlatformKey. */
static const SDL_Scancode KEY_CODES[PLATFORM_KEY_COUNT] = {
    SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT,  SDL_SCANCODE_UP,
    SDL_SCANCODE_DOWN, SDL_SCANCODE_LSHIFT, SDL_SCANCODE_ESCAPE,
    SDL_SCANCODE_F5,   SDL_SCANCODE_F9,     SDL_SCANCODE_SPACE,
};

static void notePressedKey(const SDL_KeyboardEvent* key, PlatformInput* input) {
    for (uint32_t index = 0; index < PLATFORM_KEY_COUNT && !key->repeat; index++) {
        input->keysPressed[index] |= key->scancode == KEY_CODES[index];
    }
}

static void handleEvent(const SDL_Event* event, PlatformInput* input) {
    switch (event->type) {
    case SDL_EVENT_KEY_DOWN:
        notePressedKey(&event->key, input);
        break;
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
    for (uint32_t index = 0; index < PLATFORM_KEY_COUNT; index++) {
        input->keysPressed[index] = false;
    }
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

bool platformUserFolder(const char* gameTitle, char* folder, size_t capacity) {
    char* path = SDL_GetPrefPath("Phantom", gameTitle);
    if (path == NULL) {
        platformPrintError("finding the folder for saved games");
        return false;
    }
    size_t length = SDL_strlcpy(folder, path, capacity);
    SDL_free(path);
    if (length >= capacity) {
        fprintf(stderr, "phantom: the folder for saved games has too long a path\n");
        return false;
    }
    return true;
}

void platformWindowSize(const Platform* platform, int* width, int* height) {
    if (platform->window == NULL) {
        *width = (int)platform->offscreenWidth;
        *height = (int)platform->offscreenHeight;
        return;
    }
    if (!SDL_GetWindowSize(platform->window, width, height)) {
        *width = 0;
        *height = 0;
    }
}

float platformPixelDensity(const Platform* platform) {
    if (platform->window == NULL) {
        return 1.0F;
    }
    float density = SDL_GetWindowPixelDensity(platform->window);
    return density > 0.0F ? density : 1.0F;
}
