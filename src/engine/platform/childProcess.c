#include "engine/platform/childProcess.h"

#include "engine/platform/platformState.h"

#include <stdlib.h>
#include <string.h>

struct ChildProcess {
    SDL_Process* process;
    /* The log keeps the program's output; it stays open while the program may write to it. */
    SDL_IOStream* log;
};

ChildProcess* childProcessStart(const char* const* arguments, const char* logPath) {
    ChildProcess* child = calloc(1, sizeof *child);
    if (child == NULL) {
        return NULL;
    }
    child->log = SDL_IOFromFile(logPath, "w");
    SDL_PropertiesID properties = SDL_CreateProperties();
    if (child->log == NULL || properties == 0) {
        platformPrintError("creating the log of a program");
        SDL_DestroyProperties(properties);
        childProcessRelease(child);
        return NULL;
    }
    /* SDL takes the arguments as a list of mutable pointers but does not change them. */
    SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void*)arguments);
    SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER,
                          SDL_PROCESS_STDIO_REDIRECT);
    SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_STDOUT_POINTER, child->log);
    SDL_SetBooleanProperty(properties, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
    child->process = SDL_CreateProcessWithProperties(properties);
    SDL_DestroyProperties(properties);
    if (child->process == NULL) {
        platformPrintError(arguments[0]);
        childProcessRelease(child);
        return NULL;
    }
    return child;
}

bool childProcessFinished(ChildProcess* process, bool wait, int* exitStatus) {
    int status = 0;
    if (!SDL_WaitProcess(process->process, wait, &status)) {
        return false;
    }
    *exitStatus = status;
    return true;
}

void childProcessRelease(ChildProcess* process) {
    if (process == NULL) {
        return;
    }
    if (process->process != NULL) {
        SDL_DestroyProcess(process->process);
    }
    if (process->log != NULL) {
        SDL_CloseIO(process->log);
    }
    free(process);
}

bool childProcessRunForOutput(const char* const* arguments, char* output, size_t capacity) {
    SDL_PropertiesID properties = SDL_CreateProperties();
    if (properties == 0 || capacity == 0) {
        SDL_DestroyProperties(properties);
        return false;
    }
    SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void*)arguments);
    SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER,
                          SDL_PROCESS_STDIO_NULL);
    SDL_Process* process = SDL_CreateProcessWithProperties(properties);
    SDL_DestroyProperties(properties);
    if (process == NULL) {
        platformPrintError(arguments[0]);
        return false;
    }
    size_t length = 0;
    int status = -1;
    /* SDL_ReadProcess reads the output to its end and waits for the program to exit. */
    char* data = SDL_ReadProcess(process, &length, &status);
    SDL_DestroyProcess(process);
    if (data == NULL) {
        return false;
    }
    size_t kept = length < capacity - 1 ? length : capacity - 1;
    memcpy(output, data, kept);
    output[kept] = '\0';
    SDL_free(data);
    return status == 0;
}

void childProcessPause(uint32_t milliseconds) {
    SDL_Delay(milliseconds);
}

uint32_t childProcessCoreCount(void) {
    int cores = SDL_GetNumLogicalCPUCores();
    return cores > 0 ? (uint32_t)cores : 1;
}
