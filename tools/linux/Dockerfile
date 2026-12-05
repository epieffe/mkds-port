# Build environment for the Linux versions (tools/linux/build.sh): Debian 12, so that the programs need no newer C
# library than glibc 2.36 (Knulli, ROCKNIX, muOS and current desktop distributions all have it or newer).
# - AArch64 (handhelds): the cross compiler and the arm64 SDL2 / OpenGL ES development files;
# - x86_64 (PCs): the native compiler, which also builds the game image with 32-bit pointers (-mx32).
# qemu-user runs the AArch64 programs on the PC (tests).
FROM debian:bookworm
RUN dpkg --add-architecture arm64 && apt-get update -q && apt-get install -y -q --no-install-recommends \
        build-essential cmake ninja-build python3 pkg-config file qemu-user \
        gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu libc6-dev-arm64-cross \
        libsdl2-dev libgles-dev libegl-dev \
        libsdl2-dev:arm64 libgles-dev:arm64 libegl-dev:arm64 \
    && rm -rf /var/lib/apt/lists/*
