# Builds libopus from the upstream sources as a floating-point library in
# portable C. The source lists are read from the upstream *_sources.mk
# files, so an update only needs the new files copied. The optional parts
# that use neural networks (deep packet loss concealment, DRED, OSCE) and
# the hand-written SIMD paths are not built; their headers in dnn/ are kept
# because the core includes them. Phantom decodes short sounds and the
# sound of videos and encodes only in its packaging tool, which the
# portable code serves quickly enough.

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

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/package_version" opusVersionLine)
string(REGEX MATCH "[0-9.]+" opusVersion "${opusVersionLine}")

add_library(opus STATIC
    ${opusSources} ${opusFloatSources} ${celtSources} ${silkSources} ${silkFloatSources})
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
if(UNIX AND NOT APPLE)
    target_link_libraries(opus PUBLIC m)
endif()
