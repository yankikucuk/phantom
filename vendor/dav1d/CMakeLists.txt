# Builds dav1d, the AV1 decoder of VideoLAN, from the upstream sources in
# portable C, for 8-bit pictures only. The source lists are read from the
# upstream src/meson.build, so an update only needs the new files copied.
# The files whose names end in _tmpl.c are templates that upstream builds
# once per bit depth with BITDEPTH defined; here they are built for 8 bits.
# config/config.h and config/vcs_version.h, which belong to Phantom, take the
# place of the headers that meson generates. The hand-written assembly is
# not built; vendor/README.md says why.

# Returns the files of a files(...) list under a variable of the upstream meson.build.
function(readDav1dSources variable result)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/src/meson.build" text)
    string(REGEX MATCH "${variable} = files\\(([^)]*)\\)" block "${text}")
    string(REGEX MATCHALL "'[A-Za-z0-9_/]+\\.c'" quoted "${block}")
    set(files "")
    foreach(name IN LISTS quoted)
        string(REPLACE "'" "" name "${name}")
        list(APPEND files "${CMAKE_CURRENT_SOURCE_DIR}/src/${name}")
    endforeach()
    set(${result} ${files} PARENT_SCOPE)
endfunction()

readDav1dSources(libdav1d_sources dav1dSources)
readDav1dSources(libdav1d_tmpl_sources dav1dTemplateSources)

find_package(Threads REQUIRED)

# The templates for 8-bit pictures are a library of their own, so they can carry BITDEPTH.
add_library(dav1dEightBit OBJECT ${dav1dTemplateSources})
add_library(dav1d STATIC ${dav1dSources} $<TARGET_OBJECTS:dav1dEightBit>)
if(WIN32)
    target_sources(dav1d PRIVATE src/win32/thread.c)
endif()
foreach(target IN ITEMS dav1d dav1dEightBit)
    target_include_directories(${target} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/config"
        "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_compile_definitions(${target} PRIVATE DAV1D_API= _GNU_SOURCE)
endforeach()
target_compile_definitions(dav1dEightBit PRIVATE BITDEPTH=8)
target_include_directories(dav1d SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(dav1d PUBLIC Threads::Threads)
if(UNIX AND NOT APPLE)
    target_link_libraries(dav1d PUBLIC m)
endif()
