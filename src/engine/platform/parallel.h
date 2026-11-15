#pragma once

#include <stdint.h>

/*
 * Runs independent jobs on the processor's cores, for work that the
 * engine does while it loads, such as decoding the images of sprite pages
 * and terrain materials, where each image is decoded alone and decoding
 * takes most of the loading time. The platform layer runs the jobs on SDL's
 * threads, which work on every platform that Phantom builds for.
 *
 * A job must touch nothing that another job of the same run touches, and
 * nothing of the graphics device: textures are uploaded on the main thread
 * afterwards. The simulation never runs jobs, so its results do not depend
 * on the number of cores.
 */

/* One job of a run: it does the work of the index for the context that the run was given. */
typedef void (*ParallelJob)(void* context, uint32_t index);

/*
 * Runs the job once for every index from 0 to jobCount - 1 and returns
 * when every one has ended. The calling thread takes jobs too, together
 * with up to one more thread per further logical core; when no thread can
 * be started, the calling thread runs them all. The order in which the
 * indices run is not fixed.
 */
void platformRunInParallel(ParallelJob job, void* context, uint32_t jobCount);
