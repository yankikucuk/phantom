# Cross-compiles Phantom for 64-bit Windows on a Mac, using Clang from
# Homebrew's LLVM together with the headers, libraries and linker of
# Homebrew's mingw-w64 package. The result is a set of .exe files that are
# tested on a real Windows machine.
#
# The two locations below are Homebrew's defaults. They can be overridden
# on the command line with -D llvmFolder=... and -D mingwFolder=....

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

set(llvmFolder "/opt/homebrew/opt/llvm/bin" CACHE PATH "Folder with clang and llvm-windres")
set(mingwFolder "/opt/homebrew/opt/mingw-w64/toolchain-x86_64"
    CACHE PATH "The mingw-w64 toolchain that serves as the sysroot")

set(windowsTarget x86_64-w64-mingw32)

set(CMAKE_C_COMPILER "${llvmFolder}/clang")
set(CMAKE_C_COMPILER_TARGET ${windowsTarget})
# SDL compiles a few C++ files on Windows, so C++ needs the same target.
set(CMAKE_CXX_COMPILER "${llvmFolder}/clang++")
set(CMAKE_CXX_COMPILER_TARGET ${windowsTarget})
set(CMAKE_RC_COMPILER "${llvmFolder}/llvm-windres")
set(CMAKE_AR "${llvmFolder}/llvm-ar")
set(CMAKE_RANLIB "${llvmFolder}/llvm-ranlib")
set(CMAKE_SYSROOT "${mingwFolder}")

# Libraries and headers are taken only from the sysroot, while programs
# such as the code generators of the build still run on the Mac.
set(CMAKE_FIND_ROOT_PATH "${mingwFolder}" "${mingwFolder}/${windowsTarget}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# The executables link the C runtime statically, so that they run on a
# Windows machine without any MinGW libraries installed.
set(CMAKE_EXE_LINKER_FLAGS_INIT "-static")
