# Builds libopusenc, which encodes Ogg Opus files with its own Ogg writer
# and resampler. Only the packaging tool links it. The definitions are those
# that the upstream configure step writes into config.h.

# The Speex resampler that libopusenc carries is its own small library, so
# the engine's sound can resample masters with the same code that brings
# them to 48 kHz for encoding. Its functions keep libopusenc's prefix
# (libopusenc_resampler_init and so on), which speex_resampler.h maps to
# the speex_resampler_ names; a user includes that header from src/.
add_library(speexResampler STATIC src/resample.c)
target_include_directories(speexResampler SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_definitions(speexResampler
    PUBLIC OUTSIDE_SPEEX RANDOM_PREFIX=libopusenc
    PRIVATE RESAMPLE_FULL_SINC_TABLE)
if(UNIX AND NOT APPLE)
    target_link_libraries(speexResampler PUBLIC m)
endif()

add_library(opusenc STATIC
    src/ogg_packer.c src/opus_header.c src/opusenc.c src/picture.c src/unicode_support.c)
target_include_directories(opusenc SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_definitions(opusenc PRIVATE
    OPE_BUILD
    PACKAGE_NAME="libopusenc"
    PACKAGE_VERSION="0.3")
target_link_libraries(opusenc PUBLIC opus PRIVATE speexResampler)
