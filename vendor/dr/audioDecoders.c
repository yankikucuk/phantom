/*
 * Compiles the implementations of dr_flac and dr_wav once. Phantom reads
 * sound files into memory itself and decodes them from there.
 */
#define DR_FLAC_IMPLEMENTATION
#include "dr_flac.h"

#define DR_WAV_IMPLEMENTATION
#include "dr_wav.h"
