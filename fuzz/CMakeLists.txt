# The fuzz targets, built as a library that the smoke test in tests/ uses
# on every build, and, in the fuzz preset only, as one libFuzzer program
# per target, as fuzz/README.md describes.

add_library(phantomFuzzTargets STATIC fuzzTargets.c)
target_include_directories(phantomFuzzTargets PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(phantomFuzzTargets PUBLIC phantomMatch phantomNet PRIVATE miniz
    phantomWarnings)

if(PHANTOM_FUZZ)
    foreach(target netMessage netBeacon command replay saveFile worldState mapTerrain)
        string(SUBSTRING ${target} 0 1 first)
        string(TOUPPER ${first} first)
        string(SUBSTRING ${target} 1 -1 rest)
        add_executable(fuzz${first}${rest} libFuzzerMain.c)
        target_compile_definitions(fuzz${first}${rest} PRIVATE
            FUZZ_TARGET_NAME="${target}"
            FUZZ_GAME_FOLDER="${PROJECT_SOURCE_DIR}/tests/game/data")
        target_link_libraries(fuzz${first}${rest} PRIVATE phantomFuzzTargets phantomWarnings)
        target_link_options(fuzz${first}${rest} PRIVATE -fsanitize=fuzzer)
    endforeach()
endif()
