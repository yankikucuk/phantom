#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Programs that a tool starts and waits for, such as the art tool starting
 * Blender. A program is started from its list of arguments, without a
 * command processor, so no argument needs quoting, and several may run at
 * once. The platform layer runs them through SDL's process functions,
 * which work on every platform that Phantom builds for, and a process
 * needs no window or graphics device.
 */

typedef struct ChildProcess ChildProcess;

/*
 * Starts the program named by the first argument with the arguments that
 * follow, ended by NULL. Its standard output and error go to a new file at
 * the log path. It returns NULL and prints the reason when the log cannot
 * be created or the program cannot be started.
 */
ChildProcess* childProcessStart(const char* const* arguments, const char* logPath);

/*
 * Tells whether the program has ended, waiting for it when asked to. Once
 * it has ended, the exit status is written; a program that was stopped by
 * a signal counts as a failure with a status other than zero.
 */
bool childProcessFinished(ChildProcess* process, bool wait, int* exitStatus);

/* Frees the process and closes its log; a program that still runs is left to finish alone. */
void childProcessRelease(ChildProcess* process);

/*
 * Runs the program to its end and keeps the start of its standard output,
 * at most the capacity minus one bytes, as a string. It returns false when
 * the program cannot be started or does not exit with status zero.
 */
bool childProcessRunForOutput(const char* const* arguments, char* output, size_t capacity);

/*
 * Waits for the given number of milliseconds, so that a tool polling
 * several programs with childProcessFinished does not spin on the processor.
 */
void childProcessPause(uint32_t milliseconds);

/* Returns the number of logical processor cores, at least one. */
uint32_t childProcessCoreCount(void);
