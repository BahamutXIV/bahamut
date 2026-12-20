# syntax=docker/dockerfile:1.7
#
# BahamutXIV service images.
#
# Multi-stage build:
#   deps    - Ubuntu 24.04 with the C++ toolchain and apt libraries, including
#             MariaDB Connector/C (packaged for Ubuntu).
#   builder - builds the four services and native/real-sol2 test executable.
#   auth / lobby / world / map - thin runtime images, one per service, that
#             carry only the built binary plus the settings/scripts/sql tree the
#             service reads at a repo-root working directory.
#   tools   - Python + MariaDB client image that runs tools/dbtool.py
#             against the database container.
#
# The C++ is built once in `builder`; each service target copies out just its
# binary, so `docker compose build` compiles the tree a single time.

# ---------------------------------------------------------------------------
# deps: toolchain + libraries
# ---------------------------------------------------------------------------
FROM ubuntu:24.04 AS deps

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        build-essential \
        ccache \
        cmake \
        ninja-build \
        git \
        ca-certificates \
        pkg-config \
        libssl-dev \
        libluajit-5.1-dev \
        libmariadb-dev \
        libzmq3-dev \
        python3 \
        python3-argon2 \
        python3-yaml \
        python3-jinja2 \
        python3-jsonschema \
        zlib1g-dev \
    && rm -rf /var/lib/apt/lists/*

# ---------------------------------------------------------------------------
# builder: configure + compile services and their full test executable
# ---------------------------------------------------------------------------
FROM deps AS builder

WORKDIR /src
COPY . /src

# The find modules use the apt/source prefixes, not the Windows-only ext/ drops.
# Warnings are not errors in this build.
#
# ccache and the CMake build tree ride buildkit cache mounts keyed per build
# config, so an unchanged translation unit is a compiler-cache hit even when
# the COPY above busts this layer. The `docker` preset in CMakePresets.json
# wires ccache as the compiler launcher. The build tree lives in the cache
# mount, which is not part of the committed image, so the binaries are copied
# to /out for the runtime stages. In CI these mounts persist across runs
# (docs/ci.md); a local `docker compose build` reuses buildkit's own mount
# store. ccache -z/-s make the log show this run's hits and misses, not
# cumulative totals.
# Named contexts contain metadata only. These mounts are read-only and never
# enter a committed layer; the source tree remains the filtered normal context.
# cmake/project/BahamutGitVersion.cmake applies BAHAMUT_GIT_* as GIT_* for its own
# git calls only. Exported as plain GIT_* they leak into FetchContent's git
# clone of Catch2, which dies on "working tree '/src' already exists".
#
# Compiler jobs default to the CPU count capped at one per 2 GiB of container
# memory: a cold cc1plus fleet at the full CPU count is OOM-killed on a small
# Docker Desktop VM. BAHAMUT_BUILD_JOBS overrides the computed count.
ARG BAHAMUT_BUILD_JOBS=
ENV CCACHE_DIR=/root/.ccache \
    BAHAMUT_GIT_DIR=/run/bahamut-git-dir \
    BAHAMUT_GIT_COMMON_DIR=/run/bahamut-git-common-dir \
    BAHAMUT_GIT_WORK_TREE=/src \
    GIT_OPTIONAL_LOCKS=0 \
    BAHAMUT_REQUIRE_GIT_METADATA=1
RUN --mount=type=cache,target=/src/build-linux,id=bahamut-build-linux-release \
    --mount=type=cache,target=/root/.ccache,id=bahamut-ccache-linux-release \
    --mount=type=bind,from=bahamut-git-dir,target=/run/bahamut-git-dir \
    --mount=type=bind,from=bahamut-git-common-dir,target=/run/bahamut-git-common-dir \
    jobs="$BAHAMUT_BUILD_JOBS" \
    && if [ -z "$jobs" ]; then \
        jobs="$(nproc)"; \
        memory_jobs=$(( $(awk '/MemTotal/ { print $2 }' /proc/meminfo) / 2097152 )); \
        [ "$memory_jobs" -ge 1 ] || memory_jobs=1; \
        [ "$jobs" -le "$memory_jobs" ] || jobs="$memory_jobs"; \
    fi \
    && echo "compiler jobs: $jobs" \
    && cmake --preset docker \
    && ccache -z \
    && cmake --build --preset docker -j"$jobs" \
        --target bahamut_auth bahamut_lobby bahamut_world bahamut_map bahamut_test bahamut_unit_test \
    && strip build-linux/bin/bahamut_auth build-linux/bin/bahamut_lobby \
             build-linux/bin/bahamut_world build-linux/bin/bahamut_map \
    && mkdir -p /out \
    && cp -p build-linux/bin/bahamut_auth build-linux/bin/bahamut_lobby \
            build-linux/bin/bahamut_world build-linux/bin/bahamut_map /out/ \
    && cp -p build-linux/bin/bahamut_test build-linux/bin/bahamut_unit_test /out/ \
    && mkdir -p /out/ctest \
    && find build-linux -name CTestTestfile.cmake -exec cp --parents -t /out/ctest {} + \
    && ccache -s

# ---------------------------------------------------------------------------
# runtime-base: shared runtime libraries + the repo-root asset tree
# ---------------------------------------------------------------------------
FROM ubuntu:24.04 AS runtime-base

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        libluajit-5.1-2 \
        libmariadb3 \
        libssl3 \
        libzmq5 \
        ca-certificates \
    && rm -rf /var/lib/apt/lists/*

# Services resolve settings/ and scripts/ relative to the working directory.
WORKDIR /app
COPY settings  /app/settings
COPY scripts   /app/scripts
COPY data /app/data
COPY modules /app/modules
RUN mkdir -p /app/logs /app/bin

COPY docker/entrypoint.sh /usr/local/bin/entrypoint.sh
RUN chmod +x /usr/local/bin/entrypoint.sh
ENTRYPOINT ["/usr/local/bin/entrypoint.sh"]

# ---------------------------------------------------------------------------
# Per-service runtime images. Launch flags mirror tools/dbtool.py launch.
# ---------------------------------------------------------------------------
FROM runtime-base AS auth
COPY --from=builder /out/bahamut_auth /app/bin/bahamut_auth
EXPOSE 8080
CMD ["/app/bin/bahamut_auth"]

FROM runtime-base AS lobby
COPY --from=builder /out/bahamut_lobby /app/bin/bahamut_lobby
EXPOSE 54994
CMD ["/app/bin/bahamut_lobby"]

FROM runtime-base AS world
COPY --from=builder /out/bahamut_world /app/bin/bahamut_world
# The client listener and the ZMQ router map dials into.
EXPOSE 54992 54990
CMD ["/app/bin/bahamut_world"]

FROM runtime-base AS map
COPY --from=builder /out/bahamut_map /app/bin/bahamut_map
# No EXPOSE: map listens on nothing, it dials out to world's router.
CMD ["/app/bin/bahamut_map"]

# ---------------------------------------------------------------------------
# tools: Python + MariaDB client for dbtool.py. Runs one-shot against the
# database container.
# ---------------------------------------------------------------------------
FROM ubuntu:24.04 AS tools

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        python3 \
        python3-pip \
        python3-dev \
        build-essential \
        libmariadb-dev \
        mariadb-client \
        ca-certificates \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY tools/requirements.txt /app/tools/requirements.txt
RUN pip3 install --no-cache-dir --break-system-packages -r /app/tools/requirements.txt

COPY tools    /app/tools
COPY sql      /app/sql
COPY settings /app/settings
# dbtool applies the SQL of listed modules, so it needs the same manifest and tree.
COPY modules  /app/modules

ENTRYPOINT []
CMD ["python3", "tools/dbtool.py", "check"]

# ---------------------------------------------------------------------------
# test-server: the assembled full suite and existing startup/headless tooling.
# Production services are also exercised through their own exact image IDs.
# ---------------------------------------------------------------------------
FROM runtime-base AS test-server

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        cmake \
        git \
        python3 \
        python3-pip \
        python3-dev \
        build-essential \
        libmariadb-dev \
        mariadb-client \
    && rm -rf /var/lib/apt/lists/*

COPY tools/requirements.txt /app/tools/requirements.txt
RUN pip3 install --no-cache-dir --break-system-packages -r /app/tools/requirements.txt

COPY --from=builder /out/bahamut_auth            /app/build/bin/bahamut_auth
COPY --from=builder /out/bahamut_lobby           /app/build/bin/bahamut_lobby
COPY --from=builder /out/bahamut_world           /app/build/bin/bahamut_world
COPY --from=builder /out/bahamut_map             /app/build/bin/bahamut_map
COPY --from=builder /out/bahamut_test            /app/build/bin/bahamut_test
COPY --from=builder /out/bahamut_unit_test       /app/build/bin/bahamut_unit_test
COPY --from=builder /out/ctest/build-linux/      /app/build/

COPY tools /app/tools
COPY sql   /app/sql
COPY src   /app/src
COPY cmake /app/cmake

# CTest registrations retain the builder's absolute source/build paths.
RUN ln -s /app /src && ln -s build /app/build-linux

# startup_checks resolves binaries under build/bin/<config> and falls back to
# build/bin, which is where the COPYs above put them.
ENTRYPOINT []
CMD ["sleep", "infinity"]
