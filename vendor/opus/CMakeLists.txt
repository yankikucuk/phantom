# Builds libopus from the upstream sources as a floating-point library with
# the upstream SIMD intrinsics of the target processor: NEON on 64-bit ARM,
# which every such processor has, and SSE and SSE2 on x86-64, which every
# such processor has, with SSE4.1 and AVX2 chosen at run time by libopus's
# own CPU detection (cpuid), as the upstream build does. The source lists
# are read from the upstream *_sources.mk files, so an update only needs
# the new files copied. The optional parts that use neural networks (deep
# packet loss concealment, DRED, OSCE) are not built; their headers in dnn/
# are kept because the core includes them. vendor/README.md records the
# decoding speed and the conformance check with and without the SIMD code.

# Returns the files listed under a variable of one of the upstream .mk files.
function(readOpusSources makeFile variable result)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/${makeFile}" text)
    string(REGEX MATCH "${variable} =[^\n]*\n([^\n]+\\\\\n)*[^\n]+" block "${text}")
    string(REGEX MATCHALL "[A-Za-z0-9_/]+\\.c" files "${block}")
    list(TRANSFORM files PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
    set(${result} ${files} PARENT_SCOPE)
endfunction()

readOpusSources(opus_sources.mk OPUS_SOURCES opusSources)
readOpusSources(opus_sources.mk OPUS_SOURCES_FLOAT opusFloatSources)
readOpusSources(celt_sources.mk CELT_SOURCES celtSources)
readOpusSources(silk_sources.mk SILK_SOURCES silkSources)
readOpusSources(silk_sources.mk SILK_SOURCES_FLOAT silkFloatSources)
readOpusSources(celt_sources.mk CELT_SOURCES_X86_RTCD celtX86DetectionSources)
readOpusSources(celt_sources.mk CELT_SOURCES_SSE celtSseSources)
readOpusSources(celt_sources.mk CELT_SOURCES_SSE2 celtSse2Sources)
readOpusSources(celt_sources.mk CELT_SOURCES_SSE4_1 celtSse41Sources)
readOpusSources(celt_sources.mk CELT_SOURCES_AVX2 celtAvx2Sources)
readOpusSources(celt_sources.mk CELT_SOURCES_ARM_NEON_INTR celtNeonSources)
readOpusSources(silk_sources.mk SILK_SOURCES_X86_RTCD silkX86DetectionSources)
readOpusSources(silk_sources.mk SILK_SOURCES_SSE4_1 silkSse41Sources)
readOpusSources(silk_sources.mk SILK_SOURCES_AVX2 silkAvx2Sources)
readOpusSources(silk_sources.mk SILK_SOURCES_FLOAT_AVX2 silkFloatAvx2Sources)
readOpusSources(silk_sources.mk SILK_SOURCES_ARM_NEON_INTR silkNeonSources)

# The processor that the library is built for. On a Mac the compiler may
# target another architecture than the machine's (CMAKE_OSX_ARCHITECTURES),
# and a universal build of several has no single set of intrinsics, so it
# keeps the portable code.
set(opusProcessor "${CMAKE_SYSTEM_PROCESSOR}")
if(APPLE AND CMAKE_OSX_ARCHITECTURES)
    list(LENGTH CMAKE_OSX_ARCHITECTURES opusArchitectureCount)
    if(opusArchitectureCount EQUAL 1)
        set(opusProcessor "${CMAKE_OSX_ARCHITECTURES}")
    else()
        set(opusProcessor "universal")
    endif()
endif()
# PHANTOM_OPUS_INTRINSICS=OFF builds the portable code alone, as upstream's
# OPUS_DISABLE_INTRINSICS does, which serves to measure the difference.
option(PHANTOM_OPUS_INTRINSICS "Build libopus with the SIMD intrinsics of the processor" ON)
if(NOT PHANTOM_OPUS_INTRINSICS)
    set(opusSimd none)
elseif(opusProcessor MATCHES "^(x86_64|AMD64|amd64)$")
    set(opusSimd x86)
elseif(opusProcessor MATCHES "^(arm64|aarch64|ARM64)$")
    set(opusSimd neon)
else()
    set(opusSimd none)
endif()

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/package_version" opusVersionLine)
string(REGEX MATCH "[0-9.]+" opusVersion "${opusVersionLine}")

set(opusSimdSources)
if(opusSimd STREQUAL "x86")
    set(opusSimdSources
        ${celtX86DetectionSources} ${silkX86DetectionSources} ${celtSseSources}
        ${celtSse2Sources} ${celtSse41Sources} ${silkSse41Sources} ${celtAvx2Sources}
        ${silkAvx2Sources} ${silkFloatAvx2Sources})
    # Only the files of SSE4.1 and AVX2 are compiled for those instructions;
    # libopus calls them only after cpuid has found them on the processor.
    set_source_files_properties(${celtSse41Sources} ${silkSse41Sources}
        PROPERTIES COMPILE_OPTIONS "-msse4.1")
    set_source_files_properties(${celtAvx2Sources} ${silkAvx2Sources} ${silkFloatAvx2Sources}
        PROPERTIES COMPILE_OPTIONS "-mavx;-mfma;-mavx2")
elseif(opusSimd STREQUAL "neon")
    set(opusSimdSources ${celtNeonSources} ${silkNeonSources})
endif()

add_library(opus STATIC
    ${opusSources} ${opusFloatSources} ${celtSources} ${silkSources} ${silkFloatSources}
    ${opusSimdSources})
target_include_directories(opus SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_include_directories(opus PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/celt"
    "${CMAKE_CURRENT_SOURCE_DIR}/silk"
    "${CMAKE_CURRENT_SOURCE_DIR}/silk/float"
    "${CMAKE_CURRENT_SOURCE_DIR}/dnn")
# These are the definitions that the upstream configure step writes into
# config.h for a floating-point build with variable-length arrays.
target_compile_definitions(opus PRIVATE
    OPUS_BUILD
    VAR_ARRAYS
    HAVE_LRINT
    HAVE_LRINTF
    PACKAGE_VERSION="${opusVersion}")
# These are the definitions that the upstream meson build writes for each
# processor with Clang or GCC: what the compiler builds without extra flags
# is presumed, and what needs flags is only "may have", which turns on the
# run-time detection. CPU_INFO_BY_C reads cpuid through the compiler's
# cpuid.h, which Clang provides on every system, MinGW included.
if(opusSimd STREQUAL "x86")
    target_compile_definitions(opus PRIVATE
        OPUS_X86_MAY_HAVE_SSE OPUS_X86_PRESUME_SSE
        OPUS_X86_MAY_HAVE_SSE2 OPUS_X86_PRESUME_SSE2
        OPUS_X86_MAY_HAVE_SSE4_1 OPUS_X86_MAY_HAVE_AVX2
        OPUS_HAVE_RTCD CPU_INFO_BY_C)
elseif(opusSimd STREQUAL "neon")
    target_compile_definitions(opus PRIVATE OPUS_ARM_MAY_HAVE_NEON_INTR OPUS_ARM_PRESUME_NEON_INTR)
endif()
message(STATUS "libopus SIMD: ${opusSimd} (${opusProcessor})")
if(UNIX AND NOT APPLE)
    target_link_libraries(opus PUBLIC m)
endif()
