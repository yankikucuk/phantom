#include "engine/platform/fileDialog.h"

#include "engine/platform/platformState.h"

#include <stdio.h>

/*
 * SDL may call back from another thread than the main loop's, so the
 * answer is written and read under the dialog's lock. The filter's texts
 * must stay valid until the callback, so the platform keeps them.
 */

static void receiveAnswer(void* userData, const char* const* files, int filter) {
    (void)filter;
    PlatformDialog* dialog = userData;
    SDL_LockMutex(dialog->lock);
    if (files == NULL) {
        platformPrintError("the file dialog");
        dialog->answer = PLATFORM_DIALOG_CANCELLED;
    } else if (files[0] == NULL ||
               SDL_strlcpy(dialog->path, files[0], sizeof dialog->path) >= sizeof dialog->path) {
        dialog->answer = PLATFORM_DIALOG_CANCELLED;
    } else {
        dialog->answer = PLATFORM_DIALOG_CHOSEN;
    }
    SDL_UnlockMutex(dialog->lock);
}

bool platformAskForFile(Platform* platform, PlatformDialogKind kind, const char* filterName,
                        const char* extension, const char* startPath) {
    PlatformDialog* dialog = &platform->dialog;
    if (platform->window == NULL || dialog->lock == NULL) {
        return false;
    }
    SDL_LockMutex(dialog->lock);
    bool idle = dialog->answer == PLATFORM_DIALOG_NONE;
    if (idle) {
        dialog->answer = PLATFORM_DIALOG_WAITING;
    }
    SDL_UnlockMutex(dialog->lock);
    if (!idle) {
        return false;
    }
    SDL_strlcpy(dialog->filterName, filterName, sizeof dialog->filterName);
    SDL_strlcpy(dialog->pattern, extension, sizeof dialog->pattern);
    dialog->filter = (SDL_DialogFileFilter){dialog->filterName, dialog->pattern};
    if (kind == PLATFORM_DIALOG_OPEN) {
        SDL_ShowOpenFileDialog(receiveAnswer, dialog, platform->window, &dialog->filter, 1,
                               startPath, false);
    } else {
        SDL_ShowSaveFileDialog(receiveAnswer, dialog, platform->window, &dialog->filter, 1,
                               startPath);
    }
    return true;
}

PlatformDialogAnswer platformTakeFileAnswer(Platform* platform, char* path, size_t capacity) {
    PlatformDialog* dialog = &platform->dialog;
    if (dialog->lock == NULL) {
        return PLATFORM_DIALOG_NONE;
    }
    SDL_LockMutex(dialog->lock);
    PlatformDialogAnswer answer = dialog->answer;
    if (answer == PLATFORM_DIALOG_CHOSEN && SDL_strlcpy(path, dialog->path, capacity) >= capacity) {
        fprintf(stderr, "phantom: the chosen file has too long a path\n");
        answer = PLATFORM_DIALOG_CANCELLED;
    }
    if (answer == PLATFORM_DIALOG_CHOSEN || answer == PLATFORM_DIALOG_CANCELLED) {
        dialog->answer = PLATFORM_DIALOG_NONE;
    }
    SDL_UnlockMutex(dialog->lock);
    return answer;
}
