cmake_minimum_required(VERSION 3.25)

project(Phantom VERSION 0.2.0 LANGUAGES C)

# The vendored libraries are configured first, so that the language
# settings below apply only to Phantom's own code.
# Every library, the vendored ones too, is compiled as position-independent
# code, because the static libraries are linked into the shared library
# that games use.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

include(GNUInstallDirs)
include(cmake/vendor.cmake)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# Every target of our own links this interface library, which carries the
# warning policy. Warnings are errors, so a warning can never be ignored.
add_library(phantomWarnings INTERFACE)
if(MSVC)
    target_compile_options(phantomWarnings INTERFACE /W4 /WX)
else()
    target_compile_options(phantomWarnings INTERFACE -Wall -Wextra -Werror)
endif()

option(PHANTOM_FUZZ "Build the libFuzzer programs of the fuzz targets (needs LLVM's clang)" OFF)

add_subdirectory(src)
add_subdirectory(fuzz)

include(cmake/install.cmake)

enable_testing()
add_subdirectory(tests)
