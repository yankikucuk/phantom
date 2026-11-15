#pragma once

/*
 * PHANTOM_API marks the functions of the public interface, which are the
 * only symbols the shared library exports. A game includes the public
 * headers without defining anything; the library defines PHANTOM_BUILDING
 * while it is built.
 */
#if defined(_WIN32)
#if defined(PHANTOM_BUILDING)
#define PHANTOM_API __declspec(dllexport)
#else
#define PHANTOM_API __declspec(dllimport)
#endif
#elif defined(__GNUC__) || defined(__clang__)
#define PHANTOM_API __attribute__((visibility("default")))
#else
#define PHANTOM_API
#endif
