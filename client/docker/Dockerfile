# syntax=docker/dockerfile:1
#
# The native client on Linux (docs/client/ADAPTATIONS.md, "The desktop client"): 32-bit x86 with clang and gcc 14, the
# 32-bit development headers SDL3 builds its X11, Wayland, ALSA, PulseAudio and PipeWire back ends against, and the
# 64-bit compiler for verity-clientdev (it turns each game tree's TMainForm.dfm into code). The build context is this
# folder; the checkout is mounted read-only at run time (client/docker/linux-client.sh):
#
#   docker build --target build -t verity-client-linux client/docker
#   docker run --rm --cpus=2 -v "$PWD:/src:ro" -v OUT:/out verity-client-linux sh /src/client/docker/linux-client.sh
#
# The `runtime` stage is a plain Ubuntu with only the 32-bit runtime libraries a player installs (the client
# QUICKSTART's list): the package's programs are proved there.

ARG UBUNTU=ubuntu:24.04

FROM ${UBUNTU} AS build
ENV DEBIAN_FRONTEND=noninteractive
RUN dpkg --add-architecture i386 \
 && apt-get update \
 && apt-get install -y --no-install-recommends \
      ca-certificates curl git cmake ninja-build pkg-config clang g++ g++-14 gcc-14-multilib g++-14-multilib \
      g++-multilib libwayland-bin \
      libc6-dev:i386 libx11-dev:i386 libxext-dev:i386 libxrandr-dev:i386 libxcursor-dev:i386 libxi-dev:i386 \
      libxfixes-dev:i386 libxss-dev:i386 libxtst-dev:i386 libxkbcommon-dev:i386 libwayland-dev:i386 \
      libdecor-0-dev:i386 libasound2-dev:i386 libpulse-dev:i386 libpipewire-0.3-dev:i386 \
 && rm -rf /var/lib/apt/lists/*

FROM ${UBUNTU} AS runtime
ENV DEBIAN_FRONTEND=noninteractive
COPY linux-runtime-packages.txt /tmp/
RUN dpkg --add-architecture i386 \
 && apt-get update \
 && apt-get install -y --no-install-recommends $(grep -v '^#' /tmp/linux-runtime-packages.txt) \
 && rm -rf /var/lib/apt/lists/*
