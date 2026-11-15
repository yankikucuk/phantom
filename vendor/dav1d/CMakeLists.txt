# Builds dav1d, the AV1 decoder of VideoLAN, from the upstream sources, for
# 8-bit and 10-bit pictures, with its hand-written assembly for arm64 and
# x86-64. The C source lists are read from the upstream src/meson.build, so
# an update only needs the new files copied. The files whose names end in
# _tmpl.c are templates that upstream builds once per bit depth with
# BITDEPTH defined; here they are built for 8 and for 16 bits, the second
# of which serves 10-bit and 12-bit pictures. config/config.h and
# config/vcs_version.h, which belong to Phantom, take the place of the
# headers that meson generates; the parts of them that depend on the
# assembler are tested here and written into dav1dAssembly.h and
# config.asm in the build folder, as the upstream meson.build tests them.
#
# The assembly is chosen at run time: dav1d asks the processor what it
# supports (src/arm/cpu.c, src/x86/cpu.c) and takes the fastest functions
# that it may use, so one build runs on every processor of the
# architecture. PHANTOM_DAV1D_ASSEMBLY turns it off, and it is off by
# itself on other architectures and on x86-64 without nasm.
# docs/decisions/tenthMilestoneVideo.md records what it measured.

option(PHANTOM_DAV1D_ASSEMBLY "Build the hand-written assembly of dav1d" ON)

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

# The architecture that the build is for, in the names that the assembly uses.
# A Mac build for one architecture names it in CMAKE_OSX_ARCHITECTURES, which then wins over
# the processor of the machine that builds; a build for several gets the portable C.
string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" dav1dProcessor)
if(CMAKE_OSX_ARCHITECTURES)
    set(dav1dProcessor "${CMAKE_OSX_ARCHITECTURES}")
endif()
set(dav1dArchitecture "portable")
if(PHANTOM_DAV1D_ASSEMBLY)
    if(dav1dProcessor MATCHES "^(arm64|aarch64)$")
        set(dav1dArchitecture "arm64")
    elseif(dav1dProcessor MATCHES "^(x86_64|amd64)$")
        find_program(dav1dNasm NAMES nasm)
        if(dav1dNasm)
            set(dav1dArchitecture "x86-64")
        else()
            message(STATUS "dav1d: nasm was not found, so dav1d is built in portable C")
        endif()
    endif()
endif()
message(STATUS "dav1d: assembly for ${dav1dArchitecture}")

# The assembly files of upstream's src/meson.build for both bit depths, in its order.
set(dav1dArm64Assembly
    itx.S looprestoration_common.S msac.S refmvs.S
    cdef.S filmgrain.S ipred.S loopfilter.S looprestoration.S mc.S mc_dotprod.S
    cdef16.S filmgrain16.S ipred16.S itx16.S loopfilter16.S looprestoration16.S mc16.S
    mc16_sve.S)
list(TRANSFORM dav1dArm64Assembly PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/src/arm/64/")
set(dav1dX86Assembly
    cpuid.asm msac.asm pal.asm refmvs.asm itx_avx512.asm cdef_avx2.asm itx_avx2.asm
    cdef_sse.asm itx_sse.asm
    cdef_avx512.asm filmgrain_avx512.asm ipred_avx512.asm loopfilter_avx512.asm
    looprestoration_avx512.asm mc_avx512.asm filmgrain_avx2.asm ipred_avx2.asm
    loopfilter_avx2.asm looprestoration_avx2.asm mc_avx2.asm filmgrain_sse.asm ipred_sse.asm
    loopfilter_sse.asm looprestoration_sse.asm mc_sse.asm
    cdef16_avx512.asm filmgrain16_avx512.asm ipred16_avx512.asm itx16_avx512.asm
    loopfilter16_avx512.asm looprestoration16_avx512.asm mc16_avx512.asm cdef16_avx2.asm
    filmgrain16_avx2.asm ipred16_avx2.asm itx16_avx2.asm loopfilter16_avx2.asm
    looprestoration16_avx2.asm mc16_avx2.asm cdef16_sse.asm filmgrain16_sse.asm
    ipred16_sse.asm itx16_sse.asm loopfilter16_sse.asm looprestoration16_sse.asm mc16_sse.asm)
list(TRANSFORM dav1dX86Assembly PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/src/x86/")

# The switches of dav1dAssembly.h, all off unless the architecture's tests below turn them on.
set(dav1dHaveAssembly 0)
set(dav1dArchAarch64 0)
set(dav1dArchX86 0)
set(dav1dHaveArchDirective 0)
set(dav1dArchLevel "armv8-a")
set(dav1dHaveGetauxval 0)
set(dav1dHaveElfAuxInfo 0)
foreach(extension IN ITEMS DOTPROD I8MM SVE SVE2)
    set(dav1dHaveArchext${extension} 0)
    set(dav1dHave${extension} 0)
endforeach()

if(dav1dArchitecture STREQUAL "arm64")
    include(CheckCSourceCompiles)
    include(CheckSymbolExists)
    # The .S files go through the C compiler's preprocessor, as upstream builds them.
    enable_language(ASM)
    set(dav1dHaveAssembly 1)
    set(dav1dArchAarch64 1)
    # The assembler's .arch levels, as upstream tests them, the highest that it knows winning.
    # Each directive is a top-level asm statement of its own, which the compiler emits in order.
    set(dav1dMain "int main(void) { return 0; }")
    check_c_source_compiles("__asm__(\".arch armv8-a\"); ${dav1dMain}" dav1dArchDirective)
    if(dav1dArchDirective)
        set(dav1dHaveArchDirective 1)
        foreach(level IN ITEMS armv8.2-a armv8.4-a armv8.6-a)
            string(MAKE_C_IDENTIFIER "dav1dArch${level}" result)
            check_c_source_compiles("__asm__(\".arch ${level}\"); ${dav1dMain}" ${result})
            if(${result})
                set(dav1dArchLevel "${level}")
            endif()
        endforeach()
        # Older Clang ignored a plain .arch until a feature followed it, so upstream adds +crc.
        check_c_source_compiles("__asm__(\".arch ${dav1dArchLevel}+crc\"); ${dav1dMain}"
                                dav1dArchCrc)
        if(dav1dArchCrc)
            set(dav1dArchLevel "${dav1dArchLevel}+crc")
        endif()
    endif()
    set(instructionDOTPROD "udot v0.4s, v0.16b, v0.16b")
    set(instructionI8MM "usdot v0.4s, v0.16b, v0.16b")
    set(instructionSVE "whilelt p0.s, x0, x1")
    set(instructionSVE2 "sqrdmulh z0.s, z0.s, z0.s")
    foreach(extension IN ITEMS DOTPROD I8MM SVE SVE2)
        string(TOLOWER "${extension}" name)
        set(level "")
        if(dav1dHaveArchDirective)
            set(level "__asm__(\".arch ${dav1dArchLevel}\");")
        endif()
        check_c_source_compiles(
            "${level} __asm__(\".arch_extension ${name}\"); ${dav1dMain}"
            dav1dArchext${extension})
        set(enable "")
        if(dav1dArchext${extension})
            set(dav1dHaveArchext${extension} 1)
            set(enable "__asm__(\".arch_extension ${name}\");")
        endif()
        check_c_source_compiles(
            "${level} ${enable} __asm__(\"${instruction${extension}}\"); ${dav1dMain}"
            dav1dInstruction${extension})
        if(dav1dInstruction${extension})
            set(dav1dHave${extension} 1)
        endif()
    endforeach()
    # Linux tells what the processor supports through getauxval, FreeBSD through elf_aux_info.
    check_symbol_exists(getauxval "sys/auxv.h" dav1dGetauxval)
    check_symbol_exists(elf_aux_info "sys/auxv.h" dav1dElfAuxInfo)
    if(dav1dGetauxval)
        set(dav1dHaveGetauxval 1)
    endif()
    if(dav1dElfAuxInfo)
        set(dav1dHaveElfAuxInfo 1)
    endif()
    set(dav1dArchitectureSources "${CMAKE_CURRENT_SOURCE_DIR}/src/arm/cpu.c" ${dav1dArm64Assembly})
elseif(dav1dArchitecture STREQUAL "x86-64")
    set(CMAKE_ASM_NASM_COMPILER "${dav1dNasm}")
    enable_language(ASM_NASM)
    set(dav1dHaveAssembly 1)
    set(dav1dArchX86 1)
    # Apple's symbols take a leading underscore, which x86inc.asm adds when PREFIX is defined.
    set(dav1dNasmPrefix "")
    if(APPLE)
        set(dav1dNasmPrefix "%define PREFIX 1")
    endif()
    configure_file(config/config.asm.in "${CMAKE_CURRENT_BINARY_DIR}/config.asm" @ONLY)
    set(dav1dArchitectureSources "${CMAKE_CURRENT_SOURCE_DIR}/src/x86/cpu.c" ${dav1dX86Assembly})
endif()
configure_file(config/dav1dAssembly.h.in "${CMAKE_CURRENT_BINARY_DIR}/dav1dAssembly.h" @ONLY)

find_package(Threads REQUIRED)

# The templates of each bit depth are a library of their own, so they can carry BITDEPTH.
add_library(dav1dEightBit OBJECT ${dav1dTemplateSources})
add_library(dav1dSixteenBit OBJECT ${dav1dTemplateSources})
add_library(dav1d STATIC ${dav1dSources} ${dav1dArchitectureSources}
            $<TARGET_OBJECTS:dav1dEightBit> $<TARGET_OBJECTS:dav1dSixteenBit>)
if(WIN32)
    target_sources(dav1d PRIVATE src/win32/thread.c)
endif()
foreach(target IN ITEMS dav1d dav1dEightBit dav1dSixteenBit)
    target_include_directories(${target} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/config"
        "${CMAKE_CURRENT_BINARY_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_compile_definitions(${target} PRIVATE $<$<COMPILE_LANGUAGE:C,ASM>:DAV1D_API=>
                               $<$<COMPILE_LANGUAGE:C,ASM>:_GNU_SOURCE>)
endforeach()
target_compile_definitions(dav1dEightBit PRIVATE BITDEPTH=8)
target_compile_definitions(dav1dSixteenBit PRIVATE BITDEPTH=16)
if(dav1dArchitecture STREQUAL "arm64")
    # Upstream's meson.build compiles the C of ARM builds with -fno-align-functions, and so do we.
    foreach(target IN ITEMS dav1d dav1dEightBit dav1dSixteenBit)
        target_compile_options(${target} PRIVATE $<$<COMPILE_LANGUAGE:C>:-fno-align-functions>)
    endforeach()
elseif(dav1dArchitecture STREQUAL "x86-64")
    # nasm finds config.asm in the build folder and x86inc.asm below src, as upstream's -I do.
    target_compile_options(dav1d PRIVATE
        "$<$<COMPILE_LANGUAGE:ASM_NASM>:-I${CMAKE_CURRENT_SOURCE_DIR}/src/>"
        "$<$<COMPILE_LANGUAGE:ASM_NASM>:-I${CMAKE_CURRENT_BINARY_DIR}/>")
endif()
target_include_directories(dav1d SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(dav1d PUBLIC Threads::Threads)
if(UNIX AND NOT APPLE)
    target_link_libraries(dav1d PUBLIC m)
endif()
