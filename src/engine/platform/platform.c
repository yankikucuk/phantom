#include "engine/platform/platform.h"

#include "engine/platform/platformState.h"

/*
 * The engine keeps its own main function in src/programs/phantom/main.c, so SDL's header is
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

/*
 * The platforms that live now. Each one holds a reference on SDL's video
 * subsystem, and SDL is shut down only when the last one goes: SDL_Quit
 * under a platform that still lives would unload the graphics driver's
 * library beneath it, which crashes its next frame on Vulkan. Platforms
 * are created and destroyed on the main thread, as SDL's video subsystem
 * requires, so the count needs no lock.
 */
static uint32_t livePlatforms = 0;

/* Starts SDL's video subsystem for a new platform, which then counts as live. */
static bool startVideo(void) {
    /* The engine has its own main function, so SDL is told it may start. */
    SDL_SetMainReady();
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        platformPrintError("SDL_Init");
        return false;
    }
    livePlatforms++;
    return true;
}

/* Lets go of a platform's reference on SDL, and shuts SDL down after the last platform. */
static void stopVideo(void) {
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    livePlatforms--;
    if (livePlatforms == 0) {
        SDL_Quit();
    }
}

Platform* platformCreate(const char* title, int width, int height) {
    if (!startVideo()) {
        return NULL;
    }
    Platform* platform = calloc(1, sizeof *platform);
    if (platform == NULL) {
        stopVideo();
        return NULL;
    }
    platform->dialog.lock = SDL_CreateMutex();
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
    if (width <= 0 || height <= 0) {
        fprintf(stderr, "phantom: an offscreen image of %d by %d pixels cannot be drawn\n", width,
                height);
        return NULL;
    }
    /* SDL chooses the GPU backend through the video subsystem, even when no window opens. */
    if (!startVideo()) {
        return NULL;
    }
    Platform* platform = calloc(1, sizeof *platform);
    if (platform == NULL) {
        stopVideo();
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
    SDL_DestroyMutex(platform->dialog.lock);
    free(platform);
    stopVideo();
}

#if defined(SDL_PLATFORM_APPLE)
static const SDL_Scancode SHORTCUT_LEFT = SDL_SCANCODE_LGUI;
static const SDL_Scancode SHORTCUT_RIGHT = SDL_SCANCODE_RGUI;
#else
static const SDL_Scancode SHORTCUT_LEFT = SDL_SCANCODE_LCTRL;
static const SDL_Scancode SHORTCUT_RIGHT = SDL_SCANCODE_RCTRL;
#endif

/*
 * The scan codes of the keys, in the order of PlatformKey. Shift and the
 * shortcut key are the left ones; their right twins are also read. Keys
 * are taken by their place on the keyboard, so Z stays where the user's
 * fingers expect undo whatever the layout's letters.
 */
static const SDL_Scancode KEY_CODES[PLATFORM_KEY_COUNT] = {
    SDL_SCANCODE_LEFT,     SDL_SCANCODE_RIGHT,     SDL_SCANCODE_UP,     SDL_SCANCODE_DOWN,
    SDL_SCANCODE_LSHIFT,   SDL_SCANCODE_ESCAPE,    SDL_SCANCODE_F5,     SDL_SCANCODE_F9,
    SDL_SCANCODE_SPACE,    SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_DELETE, SDL_SCANCODE_RETURN,
    SDL_SCANCODE_TAB,      SDL_SCANCODE_HOME,      SDL_SCANCODE_END,    SDL_SCANCODE_N,
    SDL_SCANCODE_O,        SDL_SCANCODE_S,         SDL_SCANCODE_Y,      SDL_SCANCODE_Z,
    SDL_SCANCODE_C,        SDL_SCANCODE_A,         SDL_SCANCODE_B,      SDL_SCANCODE_D,
    SDL_SCANCODE_E,        SDL_SCANCODE_F,         SDL_SCANCODE_G,      SDL_SCANCODE_H,
    SDL_SCANCODE_I,        SDL_SCANCODE_J,         SDL_SCANCODE_K,      SDL_SCANCODE_L,
    SDL_SCANCODE_M,        SDL_SCANCODE_P,         SDL_SCANCODE_Q,      SDL_SCANCODE_R,
    SDL_SCANCODE_T,        SDL_SCANCODE_U,         SDL_SCANCODE_V,      SDL_SCANCODE_W,
    SDL_SCANCODE_X,        SDL_SCANCODE_0,         SDL_SCANCODE_1,      SDL_SCANCODE_2,
    SDL_SCANCODE_3,        SDL_SCANCODE_4,         SDL_SCANCODE_5,      SDL_SCANCODE_6,
    SDL_SCANCODE_7,        SDL_SCANCODE_8,         SDL_SCANCODE_9,      SDL_SCANCODE_F1,
    SDL_SCANCODE_F2,       SDL_SCANCODE_F3,        SDL_SCANCODE_F4,     SDL_SCANCODE_F6,
    SDL_SCANCODE_F7,       SDL_SCANCODE_F8,        SDL_SCANCODE_F10,    SDL_SCANCODE_F11,
    SDL_SCANCODE_F12,      SDL_SCANCODE_LCTRL,     SDL_SCANCODE_LALT,   SDL_SCANCODE_PAGEUP,
    SDL_SCANCODE_PAGEDOWN, SHORTCUT_LEFT,
};

/* Returns the key a scan code stands for, or PLATFORM_KEY_COUNT for none. */
static PlatformKey keyOfScancode(SDL_Scancode scancode) {
    if (scancode == SDL_SCANCODE_RSHIFT) {
        return PLATFORM_KEY_SHIFT;
    }
    /* On Windows and Linux the shortcut key is Control, which counts as the shortcut first. */
    if (scancode == SHORTCUT_LEFT || scancode == SHORTCUT_RIGHT) {
        return PLATFORM_KEY_SHORTCUT;
    }
    if (scancode == SDL_SCANCODE_KP_ENTER) {
        return PLATFORM_KEY_ENTER;
    }
    if (scancode == SDL_SCANCODE_RCTRL) {
        return PLATFORM_KEY_CONTROL;
    }
    if (scancode == SDL_SCANCODE_RALT) {
        return PLATFORM_KEY_ALT;
    }
    for (uint32_t index = 0; index < PLATFORM_KEY_COUNT; index++) {
        if (KEY_CODES[index] == scancode) {
            return (PlatformKey)index;
        }
    }
    return PLATFORM_KEY_COUNT;
}

static void readKeys(PlatformInput* input) {
    const bool* keys = SDL_GetKeyboardState(NULL);
    for (uint32_t index = 0; index < PLATFORM_KEY_COUNT; index++) {
        input->keys[index] = keys[KEY_CODES[index]];
    }
    input->keys[PLATFORM_KEY_SHIFT] |= keys[SDL_SCANCODE_RSHIFT];
    input->keys[PLATFORM_KEY_SHORTCUT] |= keys[SHORTCUT_RIGHT];
    input->keys[PLATFORM_KEY_ENTER] |= keys[SDL_SCANCODE_KP_ENTER];
    input->keys[PLATFORM_KEY_CONTROL] |= keys[SDL_SCANCODE_RCTRL];
    input->keys[PLATFORM_KEY_ALT] |= keys[SDL_SCANCODE_RALT];
}

/*
 * Notes a pressed key. Text fields want the repeats of a held Backspace,
 * Delete or arrow, so those count every repeat; other keys count once.
 */
static void notePressedKey(const SDL_KeyboardEvent* key, PlatformInput* input) {
    PlatformKey pressed = keyOfScancode(key->scancode);
    bool repeats = pressed == PLATFORM_KEY_BACKSPACE || pressed == PLATFORM_KEY_DELETE ||
                   pressed == PLATFORM_KEY_LEFT || pressed == PLATFORM_KEY_RIGHT;
    if (pressed != PLATFORM_KEY_COUNT && (!key->repeat || repeats)) {
        input->keysPressed[pressed] = true;
    }
}

/* Appends typed text, dropping what does not fit whole into the frame's buffer. */
static void noteText(const char* text, PlatformInput* input) {
    size_t used = SDL_strlen(input->text);
    size_t length = SDL_strlen(text);
    if (used + length < PLATFORM_TEXT_CAPACITY) {
        SDL_memcpy(input->text + used, text, length + 1);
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
    case SDL_EVENT_MOUSE_WHEEL:
        input->wheel +=
            event->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event->wheel.y : event->wheel.y;
        break;
    case SDL_EVENT_TEXT_INPUT:
        noteText(event->text.text, input);
        break;
    default:
        break;
    }
}

bool platformPollEvents(Platform* platform, PlatformInput* input) {
    input->leftPressed = false;
    input->leftReleased = false;
    input->rightPressed = false;
    input->wheel = 0.0F;
    input->text[0] = '\0';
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
    input->rightDown = (buttons & SDL_BUTTON_RMASK) != 0;
    input->middleDown = (buttons & SDL_BUTTON_MMASK) != 0;
    input->mouseInWindow = SDL_GetMouseFocus() == platform->window;
    readKeys(input);
    return true;
}

void platformStartTextInput(Platform* platform) {
    if (platform->window != NULL) {
        SDL_StartTextInput(platform->window);
    }
}

void platformStopTextInput(Platform* platform) {
    if (platform->window != NULL) {
        SDL_StopTextInput(platform->window);
    }
}

uint64_t platformNanoseconds(void) {
    return SDL_GetTicksNS();
}

void platformSleep(uint32_t milliseconds) {
    SDL_Delay(milliseconds);
}

/*
 * Writes the folder that PHANTOM_USER_FOLDER names, ending in a path
 * separator and created when needed, or returns false when the variable
 * is not set. A folder that cannot be made or does not fit is refused with
 * a message, and *refused tells so.
 */
static bool overriddenUserFolder(char* folder, size_t capacity, bool* refused) {
    *refused = false;
    const char* override = SDL_getenv("PHANTOM_USER_FOLDER");
    if (override == NULL || override[0] == '\0') {
        return false;
    }
    size_t length = SDL_strlen(override);
    bool endsInSeparator = override[length - 1] == '/' || override[length - 1] == '\\';
    if (length + (endsInSeparator ? 0 : 1) >= capacity) {
        fprintf(stderr, "phantom: PHANTOM_USER_FOLDER has too long a path\n");
        *refused = true;
        return true;
    }
    SDL_snprintf(folder, capacity, "%s%s", override, endsInSeparator ? "" : "/");
    if (!SDL_CreateDirectory(folder)) {
        platformPrintError("creating the folder that PHANTOM_USER_FOLDER names");
        *refused = true;
    }
    return true;
}

bool platformUserFolder(const char* gameTitle, char* folder, size_t capacity) {
    bool refused = false;
    if (overriddenUserFolder(folder, capacity, &refused)) {
        return !refused;
    }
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
