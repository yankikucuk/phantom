# The Linux machine that Phantom's build and tests run on, as
# tools/linux/testInDocker.sh uses it. Debian's stable release (13,
# trixie) with Clang, CMake, Ninja and the headers that SDL needs for
# windows, input and sound, so the build is the one a Linux player's
# machine gets.
#
# The container has no graphics card, so it draws with Mesa's lavapipe, a
# Vulkan driver that runs on the processor (mesa-vulkan-drivers), through
# the Vulkan loader (libvulkan1, which libvulkan-dev brings). SDL's
# offscreen video driver gives SDL's GPU interface a Vulkan instance
# without a display. The Mesa of Debian 12 lost memory with every frame,
# so the container moved to Debian 13; docs/decisions/tenthMilestoneLinuxGpu.md
# explains the choice. The image is pinned by its digest, as it was
# measured with Debian 13.7; its packages follow Debian's point releases.
FROM debian:trixie@sha256:9c6e381421d0f48d1b8133e573f33c185ee16cbf505eda9c4a8a4791b25ea8a6

RUN apt-get update && apt-get install -y --no-install-recommends \
        ca-certificates clang clang-tidy cmake ninja-build git python3 pkg-config \
        libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev \
        libxfixes-dev libxtst-dev libdrm-dev libgbm-dev \
        libxkbcommon-dev libwayland-dev wayland-protocols libdecor-0-dev \
        libasound2-dev libpulse-dev libpipewire-0.3-dev libudev-dev libdbus-1-dev \
        libgl-dev libegl-dev libvulkan-dev \
        mesa-vulkan-drivers \
    && rm -rf /var/lib/apt/lists/*

ENV CC=clang CXX=clang++
# A container has no display, and SDL tries its offscreen driver only when
# asked for it. That driver loads Vulkan and opens windows that are never
# shown, which is all the tests need.
ENV SDL_VIDEO_DRIVER=offscreen
WORKDIR /phantom
