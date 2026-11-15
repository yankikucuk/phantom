#pragma once

#include "engine/platform/platform.h"

#include <stdbool.h>
#include <stddef.h>

/*
 * The system's own dialogs for choosing a file to open or a place to save
 * one, as the map editor asks for its maps. A dialog does not hold the
 * main loop: platformAskForFile opens it and returns at once, and the loop
 * asks platformTakeFileAnswer each frame until the user has chosen or
 * cancelled. One dialog is open at a time, and a program that closes
 * while one is open must first wait for its answer, because the answer
 * is written into the platform.
 */

typedef enum PlatformDialogKind {
    PLATFORM_DIALOG_OPEN,
    PLATFORM_DIALOG_SAVE,
} PlatformDialogKind;

typedef enum PlatformDialogAnswer {
    /* No dialog is open, or its answer was taken already. */
    PLATFORM_DIALOG_NONE,
    /* The dialog is still open. */
    PLATFORM_DIALOG_WAITING,
    PLATFORM_DIALOG_CHOSEN,
    /* The user cancelled the dialog, or it failed; the reason is printed then. */
    PLATFORM_DIALOG_CANCELLED,
} PlatformDialogAnswer;

/*
 * Opens a dialog that offers files with the extension, such as "phx",
 * described by the filter's name, starting in the folder or at the file of
 * the start path when it is not NULL. It returns false when a dialog is
 * open already or the platform has no window.
 */
bool platformAskForFile(Platform* platform, PlatformDialogKind kind, const char* filterName,
                        const char* extension, const char* startPath);

/*
 * Tells how the open dialog stands. When the user has chosen a file, its
 * path is written into the buffer and the answer is forgotten; a path that
 * does not fit the buffer counts as cancelled.
 */
PlatformDialogAnswer platformTakeFileAnswer(Platform* platform, char* path, size_t capacity);
