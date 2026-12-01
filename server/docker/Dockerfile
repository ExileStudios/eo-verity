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
#   release-bin  the two stripped binaries alone, for the release packages (verity-release:
#              docker build --target release-bin --output type=local,dest=DIR)
#   ci-bin     for CI's LXC check (.github/workflows/lxc.yml): release-bin's programs in release-bin/, and
#              verity-release and verity-worldfixture in ci-bin/, which make the template and its test world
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
# Both downloads (the clone with its checkout, and the vcpkg tool that bootstrap-vcpkg.sh fetches from GitHub's
# release assets) can fail for a moment, so each is tried up to 5 times, 15, 30, 60 and 120 seconds apart, starting
# clean each time. What they fetch is pinned (the commit, and the tool whose SHA-512 the script checks), so a retry
# makes the same files. Each command is quoted whole so that sh -c expands it afresh on every try.
# hadolint ignore=SC2016
RUN retry() { \
      attempt=1; delay=15; \
      until sh -c "$1"; do \
        if [ "$attempt" -ge 5 ]; then echo "failed 5 times: $1" >&2; return 1; fi; \
        echo "attempt $attempt of 5 failed; again in ${delay}s: $1" >&2; \
        sleep "$delay"; attempt=$((attempt + 1)); delay=$((delay * 2)); \
      done; \
    } \
 && retry 'rm -rf "$VCPKG_ROOT" && git clone --filter=blob:none https://github.com/microsoft/vcpkg.git "$VCPKG_ROOT" \
      && git -C "$VCPKG_ROOT" checkout --quiet "$VCPKG_COMMIT"' \
 && retry 'rm -f "$VCPKG_ROOT/vcpkg" && "$VCPKG_ROOT/bootstrap-vcpkg.sh" -disableMetrics'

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
# stripped, in /release-bin. A program with no target yet is left out, and verity-release names it.
RUN mkdir /release-bin \
 && cp build/linux-gcc-image/server/verity-server build/linux-gcc-image/server/verity-dbtool /release-bin/ \
 && for program in verity-worldtool verity-assets verity-soundfont verity-egfpatch; do \
      found=$(find build/linux-gcc-image -name CMakeFiles -prune -o -type f -name "$program" -print); \
      if [ -z "$found" ]; then continue; fi; \
      if [ "$(echo "$found" | wc -l)" -ne 1 ]; then echo "$program: built more than once: $found"; exit 1; fi; \
      strip "$found" && cp "$found" /release-bin/; \
    done

FROM scratch AS release-bin
COPY --from=build /release-bin/ /

FROM build AS ci-files
RUN mkdir /ci-bin \
 && for program in verity-release verity-worldfixture; do \
      found=$(find build/linux-gcc-image -name CMakeFiles -prune -o -type f -name "$program" -print); \
      if [ -z "$found" ] || [ "$(echo "$found" | wc -l)" -ne 1 ]; then \
        echo "$program: not built once: $found"; exit 1; \
      fi; \
      strip "$found" && cp "$found" /ci-bin/; \
    done

FROM scratch AS ci-bin
COPY --from=build /release-bin/ /release-bin/
COPY --from=ci-files /ci-bin/ /ci-bin/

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
