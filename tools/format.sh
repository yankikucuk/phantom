#!/bin/sh
# Formats Phantom's own C code with clang-format from Homebrew's LLVM.
#
# Usage: tools/format.sh          rewrites the files in place
#        tools/format.sh --check  only reports files that need formatting
#
# The vendored libraries in vendor/ are never touched. Set CLANG_FORMAT to
# use another clang-format binary.
set -eu

root="$(cd "$(dirname "$0")/.." && pwd)"
clangFormat="${CLANG_FORMAT:-/opt/homebrew/opt/llvm/bin/clang-format}"

cd "$root"
if [ "${1:-}" = "--check" ]; then
    find src include tests fuzz templates -name '*.c' -o -name '*.h' | xargs "$clangFormat" --dry-run --Werror
else
    find src include tests fuzz templates -name '*.c' -o -name '*.h' | xargs "$clangFormat" -i
fi
