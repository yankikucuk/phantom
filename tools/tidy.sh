#!/bin/sh
# Runs clang-tidy from Homebrew's LLVM over Phantom's own C code.
#
# Usage: tools/tidy.sh [preset]
#
# The preset's build folder must already be configured, because clang-tidy
# reads the compile commands from it; the default preset is "debug". The
# vendored libraries in vendor/ are not checked. Set CLANG_TIDY to use
# another clang-tidy binary.
set -eu

root="$(cd "$(dirname "$0")/.." && pwd)"
clangTidy="${CLANG_TIDY:-/opt/homebrew/opt/llvm/bin/clang-tidy}"
buildFolder="$root/build/${1:-debug}"

if [ ! -f "$buildFolder/compile_commands.json" ]; then
    echo "tidy: configure first, for example: cmake --preset ${1:-debug}" >&2
    exit 1
fi

cd "$root"
# The libFuzzer driver is compiled only by the fuzz preset, so it is checked only there.
skipDriver="fuzz/libFuzzerMain.c"
if grep -q "libFuzzerMain.c" "$buildFolder/compile_commands.json"; then
    skipDriver="none"
fi
find src tests fuzz -name '*.c' -not -path 'tests/fixtures/*' -not -path "$skipDriver" |
    xargs "$clangTidy" --quiet -p "$buildFolder"
