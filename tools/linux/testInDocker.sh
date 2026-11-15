#!/bin/sh
# Builds Phantom and runs its tests on Linux, in a Docker container on the
# developer's machine. The repository is mounted read-only, so nothing of
# the Linux build reaches the Mac's build folders; the build lives in a
# Docker volume between runs.
#
# The container draws with Mesa's lavapipe, a Vulkan driver on the
# processor, so the tests that draw run there too, and the run fails when
# any test reports itself skipped. With --no-gpu the container hides every
# Vulkan driver from the loader, as on a machine with no graphics card at
# all, and the tests that draw report themselves skipped instead.
# docs/decisions/tenthMilestoneLinuxGpu.md explains both ways.
#
#   tools/linux/testInDocker.sh [--no-gpu] [ctest arguments...]
set -eu

root="$(cd "$(dirname "$0")/../.." && pwd)"
image=phantom-linux
# The volume is named after the Debian release, so a build made by another
# release's compiler is never reused.
buildVolume=phantom-linux-trixie-build

# The loader reads its list of drivers from VK_DRIVER_FILES; a file that
# does not exist leaves it with none. A run without a driver keeps its own
# build, so the pictures that a run with one drew cannot stand in for the
# pictures it skips.
gpu=lavapipe
if [ "${1:-}" = "--no-gpu" ]; then
    gpu=none
    buildVolume=phantom-linux-trixie-nogpu-build
    shift
fi

# A git worktree's .git is a file that points into the main repository's
# .git folder, so that folder is mounted at the same path for git to work.
gitMount=""
if [ -f "$root/.git" ]; then
    commonGitFolder="$(git -C "$root" rev-parse --path-format=absolute --git-common-dir)"
    gitMount="-v $commonGitFolder:$commonGitFolder:ro"
fi

docker build -t "$image" "$root/tools/linux"
# shellcheck disable=SC2086 # gitMount is either empty or two words on purpose.
docker run --rm \
    -v "$root:/phantom:ro" $gitMount \
    -v "$buildVolume:/build" \
    -e "PHANTOM_GPU=$gpu" \
    "$image" sh -c '
        set -eu
        if [ "$PHANTOM_GPU" = none ]; then
            export VK_DRIVER_FILES=/nonexistent/noDriver.json
        fi
        git config --global --add safe.directory /phantom
        cmake -S /phantom -B /build -G Ninja -D CMAKE_BUILD_TYPE=RelWithDebInfo
        cmake --build /build
        ctest --test-dir /build --output-on-failure --output-log /build/lastRun.log \
            -j "$(nproc)" "$@"
        # A test that cannot reach the driver skips itself rather than fail,
        # so with the driver present a skip means the drawing went untested.
        if [ "$PHANTOM_GPU" = lavapipe ] && grep -q "\*\*\*Skipped" /build/lastRun.log; then
            echo "testInDocker: tests were skipped although lavapipe should draw them" >&2
            exit 1
        fi
    ' sh "$@"
