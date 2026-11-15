# The Linux machine that Phantom's build and tests run on, as
# tools/linux/testInDocker.sh uses it. Debian's stable release with Clang,
# CMake, Ninja and the headers that SDL needs for windows, input and sound,
# so the build is the one a Linux player's machine gets.
FROM debian:bookworm

RUN apt-get update && apt-get install -y --no-install-recommends \
        ca-certificates clang clang-tidy cmake ninja-build git python3 pkg-config \
        libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev \
        libxfixes-dev libxtst-dev libdrm-dev libgbm-dev \
        libxkbcommon-dev libwayland-dev wayland-protocols libdecor-0-dev \
        libasound2-dev libpulse-dev libpipewire-0.3-dev libudev-dev libdbus-1-dev \
        libgl-dev libegl-dev libvulkan-dev \
    && rm -rf /var/lib/apt/lists/*

ENV CC=clang CXX=clang++
WORKDIR /phantom
