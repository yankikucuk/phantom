# Builds the FLAC and WAV decoders of dr_libs from their single upstream
# headers. audioDecoders.c, which belongs to Phantom, compiles both
# implementations once, without their file and allocation helpers that
# Phantom does not use.

add_library(drAudio STATIC audioDecoders.c)
target_include_directories(drAudio SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
