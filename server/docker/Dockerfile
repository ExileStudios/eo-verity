# syntax=docker/dockerfile:1
#
# The 0.0.28 game server on Linux (docs/server/DOCKER.md). Build from the repository root:
#
#   docker build -f server/docker/Dockerfile -t verity-server .
#
# Stages:
#   toolchain  gcc, clang, CMake, Ninja and vcpkg at the manifest's baseline
#   deps       the vcpkg dependencies (Boost, SQLite, OpenSSL, libsodium, GoogleTest), built once and cached
#   build      the server, preset linux-gcc-image (Release, MySQL and wss built in, no tests)
#   release-bin  the release's stripped Linux programs alone, for the release packages (verity-release:
#              docker build --target release-bin --output type=local,dest=DIR)
#   runtime    (default) verity-server and verity-dbtool on a plain Ubuntu, as an unprivileged user
#
# JOBS bounds the parallelism of every compile (vcpkg and CMake), so the build uses at most that many CPUs.

ARG UBUNTU=ubuntu:24.04

FROM ${UBUNTU} AS toolchain
ARG JOBS=2
ARG VCPKG_COMMIT=2f8bf7a5bad48aaef99d80b221fca712f016ab8f
ENV DEBIAN_FRONTEND=noninteractive \
    VCPKG_ROOT=/opt/vcpkg \
    VCPKG_MAX_CONCURRENCY=${JOBS} \
    VCPKG_DISABLE_METRICS=1 \
    CMAKE_BUILD_PARALLEL_LEVEL=${JOBS}
# python3 is for vcpkg: its tomlplusplus port builds with Meson, which runs on it.
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      build-essential g++ clang cmake ninja-build git curl zip unzip tar pkg-config python3 ca-certificates perl \
      linux-libc-dev autoconf autoconf-archive automake libtool libclang-rt-18-dev llvm-18 \
 && rm -rf /var/lib/apt/lists/*
RUN git clone --filter=blob:none https://github.com/microsoft/vcpkg.git "$VCPKG_ROOT" \
 && git -C "$VCPKG_ROOT" checkout --quiet "$VCPKG_COMMIT" \
 && "$VCPKG_ROOT/bootstrap-vcpkg.sh" -disableMetrics

FROM toolchain AS deps
WORKDIR /deps
COPY vcpkg.json vcpkg-configuration.json ./
COPY cmake/vcpkg-overlay cmake/vcpkg-overlay
# vcpkg's binary cache lives in a BuildKit cache mount: a manifest change rebuilds only the ports it touches.
RUN --mount=type=cache,target=/root/.cache/vcpkg \
    "$VCPKG_ROOT/vcpkg" install --triplet x64-linux --x-install-root=/opt/vcpkg_installed \
      --x-feature=server --x-feature=mysql --x-feature=tls --x-feature=tools --x-feature=tests

FROM deps AS build
WORKDIR /src
COPY . .
RUN cmake --preset linux-gcc-image -DVCPKG_INSTALLED_DIR=/opt/vcpkg_installed \
 && cmake --build --preset linux-gcc-image \
 && strip build/linux-gcc-image/server/verity-server build/linux-gcc-image/server/verity-dbtool
# The release's Linux programs (tools/release/Release.h): the server, the dbtool and the tools packages' programs,
# stripped, in /release-bin. A program with no target is left out, and verity-release names it.
RUN mkdir /release-bin \
 && cp build/linux-gcc-image/server/verity-server build/linux-gcc-image/server/verity-dbtool /release-bin/ \
 && for program in verity-assets verity-soundfont verity-egfpatch; do \
      found=$(find build/linux-gcc-image -name CMakeFiles -prune -o -type f -name "$program" -print); \
      if [ -z "$found" ]; then continue; fi; \
      if [ "$(echo "$found" | wc -l)" -ne 1 ]; then echo "$program: built more than once: $found"; exit 1; fi; \
      strip "$found" && cp "$found" /release-bin/; \
    done

FROM scratch AS release-bin
COPY --from=build /release-bin/ /

FROM ${UBUNTU} AS runtime
ARG VERITY_VERSION=dev
LABEL org.opencontainers.image.title="EO Verity server" \
      org.opencontainers.image.version="${VERITY_VERSION}"
# libquadmath0: gcc's quad-precision maths, which Boost's charconv (used by Boost.MySQL) links dynamically.
RUN apt-get update \
 && apt-get install -y --no-install-recommends libquadmath0 \
 && rm -rf /var/lib/apt/lists/*
RUN useradd --system --uid 10001 --home-dir /srv/eo verity \
 && mkdir -p /srv/eo \
 && chown verity /srv/eo
COPY --from=build /src/build/linux-gcc-image/server/verity-server /src/build/linux-gcc-image/server/verity-dbtool \
     /usr/local/bin/
COPY server/config/verity.example.ini /usr/share/verity/verity.example.ini
COPY server/sql/ /usr/share/verity/sql/
# The server folder: the game's runtime files (config/server.ini, maps/, pub/, quests/, ...) and data/, mounted here.
WORKDIR /srv/eo
VOLUME ["/srv/eo"]
# The original TCP port (server.ini's default) and the WebSocket port. Every [section] key of config/verity.ini can be
# set as VERITY_<SECTION>_<KEY>; the MySQL password as VERITY_DB_PASSWORD (docs/server/CONFIG.md).
EXPOSE 8078 8079
USER verity
STOPSIGNAL SIGTERM
ENTRYPOINT ["verity-server", "--root", "/srv/eo"]
