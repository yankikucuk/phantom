# Builds libopusenc, which encodes Ogg Opus files with its own Ogg writer
# and resampler. Only the packaging tool links it. The definitions are those
# that the upstream configure step writes into config.h.

add_library(opusenc STATIC
    src/ogg_packer.c src/opus_header.c src/opusenc.c src/picture.c src/resample.c
    src/unicode_support.c)
target_include_directories(opusenc SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_definitions(opusenc PRIVATE
    OPE_BUILD
    OUTSIDE_SPEEX
    RANDOM_PREFIX=libopusenc
    RESAMPLE_FULL_SINC_TABLE
    PACKAGE_NAME="libopusenc"
    PACKAGE_VERSION="0.3")
target_link_libraries(opusenc PUBLIC opus)
