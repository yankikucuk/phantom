#!/bin/sh
# Builds Phantom and runs its tests on Linux, in a Docker container on the
# developer's machine. The repository is mounted read-only, so nothing of
# the Linux build reaches the Mac's build folders; the build lives in a
# Docker volume between runs. The tests that need a graphics card report
# themselves skipped in the container.
#
#   tools/linux/testInDocker.sh [ctest arguments...]
set -eu

root="$(cd "$(dirname "$0")/../.." && pwd)"
image=phantom-linux
docker build -t "$image" "$root/tools/linux"
docker run --rm \
    -v "$root:/phantom:ro" \
    -v phantom-linux-build:/build \
    "$image" sh -c '
        set -eu
        git config --global --add safe.directory /phantom
        cmake -S /phantom -B /build -G Ninja -D CMAKE_BUILD_TYPE=RelWithDebInfo
        cmake --build /build
        ctest --test-dir /build --output-on-failure -j "$(nproc)" "$@"
    ' sh "$@"
