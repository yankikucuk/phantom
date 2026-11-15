/*
 * The configuration of dav1d for Phantom. Upstream generates this file
 * with meson; Phantom writes it once for every platform it builds on, as
 * vendor/README.md explains. dav1d decodes 8-bit and high-bit-depth
 * pictures with its own threads. The switches of the architecture and the
 * assembler come from dav1dAssembly.h, which the build writes after testing
 * the assembler; every other architecture is off.
 */
#ifndef PHANTOM_DAV1D_CONFIG_H
#define PHANTOM_DAV1D_CONFIG_H

#define CONFIG_8BPC 1
#define CONFIG_16BPC 1
#define CONFIG_LOG 1
/*
 * Upstream trims the portable functions that the build guarantees, such as
 * NEON on arm64, out of release builds. Phantom keeps them, so that
 * videoDecoderUseAssembly(false) truly decodes in portable C, which the
 * tests compare with the assembly.
 */
#define TRIM_DSP_FUNCTIONS 0
#define ENDIANNESS_BIG 0

#include "dav1dAssembly.h"

#define ARCH_ARM 0
#define ARCH_X86_32 0
#define ARCH_PPC64LE 0
#define ARCH_RISCV 0
#define ARCH_RV32 0
#define ARCH_RV64 0
#define ARCH_LOONGARCH 0
#define ARCH_LOONGARCH32 0
#define ARCH_LOONGARCH64 0

#define HAVE_C11_GENERIC 1
#define HAVE_DLSYM 0
#define HAVE_PTHREAD_NP_H 0
#define HAVE_PTHREAD_GETAFFINITY_NP 0
#define HAVE_PTHREAD_SETAFFINITY_NP 0
#define HAVE_PTHREAD_SET_NAME_NP 0

#ifdef _WIN32
#define _WIN32_WINNT 0x0601
#define UNICODE 1
#define _UNICODE 1
#define __USE_MINGW_ANSI_STDIO 1
#define HAVE_CLOCK_GETTIME 0
#define HAVE_SIGACTION 0
#define HAVE_POSIX_MEMALIGN 0
#define HAVE_MEMALIGN 0
#define HAVE_ALIGNED_ALLOC 0
#define HAVE_SYS_TYPES_H 1
#define HAVE_UNISTD_H 1
#define HAVE_IO_H 1
#define HAVE_PTHREAD_SETNAME_NP 0
#elif defined(__APPLE__)
/* Apple's symbols take a leading underscore, which the arm64 assembly adds when PREFIX is set. */
#define PREFIX 1
#define HAVE_CLOCK_GETTIME 1
#define HAVE_SIGACTION 1
#define HAVE_POSIX_MEMALIGN 1
#define HAVE_MEMALIGN 0
#define HAVE_ALIGNED_ALLOC 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_UNISTD_H 1
#define HAVE_IO_H 0
/* macOS has pthread_setname_np, but it names only the calling thread, unlike Linux. */
#define HAVE_PTHREAD_SETNAME_NP 0
#else
#define HAVE_CLOCK_GETTIME 1
#define HAVE_SIGACTION 1
#define HAVE_POSIX_MEMALIGN 1
#define HAVE_MEMALIGN 1
#define HAVE_ALIGNED_ALLOC 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_UNISTD_H 1
#define HAVE_IO_H 0
#define HAVE_PTHREAD_SETNAME_NP 1
#endif

#endif
