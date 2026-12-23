# syntax=docker/dockerfile:1.7
#
# Commit-image Dockerfile (SMALL form, PREFERRED) — builds ON TOP of the org C/C++ base
# image (ghcr.io/savantenvs/base). The base already provides debian + clang/llvm +
# libFuzzer/afl++ + the identities + the build-contract ENV, so this only adds the
# per-commit build (built on top of the prebuilt base, rather than building the toolchain in-image).
#
# Build (from the repo root):
#   DOCKER_BUILDKIT=1 docker build -f mayhem/Dockerfile \
#       --build-arg COMMIT=$(git rev-parse HEAD) \
#       [--build-arg SOURCE_DATE_EPOCH=$(date +%s)] \
#       -t mytag .

# The org base, pinned to a fixed DATE-tagged base (YYYYMMDD; shared by all integrations
# minted against it). Use the current dated tag; pin by digest in production: ...base@sha256:<digest>.
FROM ghcr.io/savantenvs/base:20261023

ARG COMMIT
ARG REPO_URL
# SOURCE_DATE_EPOCH stays an ARG (available to build.sh); do NOT bake it as an ENV — an
# empty value breaks clang ("must be a non-negative decimal integer") both here and for
# any in-image rebuild. build.sh unsets it when empty.
ARG SOURCE_DATE_EPOCH

# Sanitizer override: the base exports SANITIZER_FLAGS (ASan+UBSan, halting) as the default.
# To change it for a build (e.g. ASan-only, or add MSan): --build-arg SANITIZER_FLAGS="...".
# Declare it WITHOUT a default (no '='): an undefaulted ARG lets the base ENV flow through to
# build.sh when not passed, and an explicit --build-arg overrides it. (An empty default — `=` —
# would instead shadow the base ENV and silently wipe the sanitizers.)
ARG SANITIZER_FLAGS
# Coverage (optional, off by default): instrument the TEST build to measure how much of the project
# the suite exercises — --build-arg COVERAGE_FLAGS="-fprofile-instr-generate -fcoverage-mapping".
# Empty by default (no effect on the normal oracle build); build.sh appends it to the test build only.
ARG COVERAGE_FLAGS=
# Build parallelism (optional). build.sh falls back to nproc when unset: --build-arg MAYHEM_JOBS=8
ARG MAYHEM_JOBS=

# If mayhem/build.sh needs EXTRA apt packages, install them as root before the build
# (re-pin to SOURCE_DATE_EPOCH first for reproducibility — repro-sources-list.sh ships
# in the base):
#   USER root
#   RUN [ -n "$SOURCE_DATE_EPOCH" ] && repro-sources-list.sh || true ; \
#       apt-get update && apt-get install -yq --no-install-recommends <pkgs> \
#    && rm -rf /var/lib/apt/lists/*
#   USER mayhem

# Anything the upstream build would download, or a library apt lacks or ships at the wrong version, is
# built once from pinned source into a static prefix under /opt/toolchains/deps/<name>-<version>/
# (root-owned, world-readable, no .so); build.sh just points at it, e.g. via PKG_CONFIG_PATH
# (SPEC §6.2 item 19). The source stays in $d/src and the build runs out of tree with -gdwarf-3, so
# backtraces show /opt/toolchains/deps/... paths and the harness binary stays DWARF <= 3. Example:
#   USER root
#   ARG JANSSON_VER=2.14.1
#   ARG JANSSON_SHA256=<sha256 of the tarball>
#   RUN d=/opt/toolchains/deps/jansson-${JANSSON_VER} && mkdir -p "$d/src" /tmp/dep-build \
#    && curl -fsSL -o /tmp/dep.tgz \
#         https://github.com/akheron/jansson/releases/download/v${JANSSON_VER}/jansson-${JANSSON_VER}.tar.gz \
#    && echo "${JANSSON_SHA256}  /tmp/dep.tgz" | sha256sum -c - \
#    && tar -xzf /tmp/dep.tgz --strip-components=1 -C "$d/src" && cd /tmp/dep-build \
#    && "$d/src/configure" --prefix="$d" --disable-shared --enable-static CFLAGS="-O2 -g -gdwarf-3" \
#    && make -j"$(nproc)" install \
#    && cd / && rm -rf /tmp/dep-build /tmp/dep.tgz && chmod -R a+rX "$d"
#   USER mayhem

# Build dependencies. libjpeg and zlib come from apt (pinned through SOURCE_DATE_EPOCH). vkdt's headers need
# Vulkan 1.4.350 *types* (qvk.h uses VK_KHR_unified_image_layouts etc.), newer than Debian's libvulkan-dev, so
# the headers are cached under /opt/toolchains/deps (SPEC 6.2 item 19); no Vulkan library or device is needed.
USER root
RUN [ -n "$SOURCE_DATE_EPOCH" ] && repro-sources-list.sh || true ; \
    apt-get update && apt-get install -yq --no-install-recommends libjpeg-dev zlib1g-dev python3 libpugixml-dev libomp-dev \
 && rm -rf /var/lib/apt/lists/*
ARG VKH_VER=1.4.350
ARG VKH_SHA256=6dd105e5cc7ddab6e7b611ae2c1872740d1727557cc8bf9daf13d6de1e4b3999
RUN d=/opt/toolchains/deps/vulkan-headers-${VKH_VER} && mkdir -p "$d/src" \
 && curl -fsSL -o /tmp/vkh.tgz https://github.com/KhronosGroup/Vulkan-Headers/archive/refs/tags/v${VKH_VER}.tar.gz \
 && echo "${VKH_SHA256}  /tmp/vkh.tgz" | sha256sum -c - \
 && tar -xzf /tmp/vkh.tgz --strip-components=1 -C "$d/src" \
 && mkdir -p "$d/include" && cp -r "$d/src/include/vulkan" "$d/src/include/vk_video" "$d/include/" \
 && rm -f /tmp/vkh.tgz && chmod -R a+rX "$d"
# rawspeed (the raw decoder behind the i-raw module), built as upstream does but with the fuzzing sanitizers: it
# is the code i-raw hands the untrusted file to. Not the commit vkdt's flat.mk pins (2baa3a2): i-raw/main.cc does
# not compile against it (wbCoeffs became an Optional in 5efd92f545, "main.cc:311: type Optional<std::array<float,
# 4>> does not provide a subscript operator"), so this is that commit's parent, the newest one main.cc builds with. Static, -g -gdwarf-3, so backtraces show /opt/toolchains/deps/rawspeed-*/src paths.
USER root
ARG RS_COMMIT=8154697d910f3843cfc60ffbc985a286a9d3f2d1
ARG RS_SHA256=4e4e97b41b7a16abec3f357d8977ae046aafc6a0b7483a5a2ccc37fee731808f
RUN d=/opt/toolchains/deps/rawspeed-8154697 && mkdir -p "$d/src" /tmp/dep-build \
 && curl -fsSL -o /tmp/rs.tgz https://github.com/darktable-org/rawspeed/archive/${RS_COMMIT}.tar.gz \
 && echo "${RS_SHA256}  /tmp/rs.tgz" | sha256sum -c - \
 && tar -xzf /tmp/rs.tgz --strip-components=1 -C "$d/src" && cd /tmp/dep-build \
 && cmake -G Ninja "$d/src" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=0 -DRAWSPEED_ENABLE_WERROR=OFF -DRAWSPEED_ENABLE_LTO=off \
      -DRAWSPEED_ENABLE_DEBUG_INFO=off -DBUILD_BENCHMARKING=off -DBUILD_FUZZERS=off -DBUILD_TOOLS=off -DBUILD_DOCS=off \
      -DBINARY_PACKAGE_BUILD=on -DUSE_XMLLINT=OFF -DCMAKE_C_FLAGS="-g -gdwarf-3 $SANITIZER_FLAGS" -DCMAKE_CXX_FLAGS="-g -gdwarf-3 $SANITIZER_FLAGS" \
 && ninja rawspeed && mkdir -p "$d/lib" "$d/include" && cp librawspeed.a "$d/lib/" \
 && mkdir -p "$d/build/src" && (cd src && find . -name '*.h' -exec cp --parents {} "$d/build/src/" \;) \
 && cd / && rm -rf /tmp/dep-build /tmp/rs.tgz && chmod -R a+rX "$d"
# motioncam-decoder (the .mcraw container and frame decoder behind the i-mcraw module), at the commit vkdt's own
# build pins (src/pipe/modules/i-mcraw/flat.mk MCRAW_COMMIT, the hanatos fork). Its two source files are compiled
# as upstream's CMakeLists does, with the fuzzing sanitizers, since they parse the untrusted file.
USER root
ARG MC_SHA256=e1ffc6d4f4f33fd5c2c5d6910cd8a1e5fc5e62c56fe51a7acd9da14a5fffd5a6
RUN d=/opt/toolchains/deps/motioncam-d4f1f7d && mkdir -p "$d/src" "$d/lib" /tmp/dep-build \
 && curl -fsSL -o /tmp/mc.tgz https://github.com/hanatos/motioncam-decoder/archive/d4f1f7d.tar.gz \
 && echo "${MC_SHA256}  /tmp/mc.tgz" | sha256sum -c - \
 && tar -xzf /tmp/mc.tgz --strip-components=1 -C "$d/src" && cd /tmp/dep-build \
 && for f in Decoder RawData; do clang++ -std=c++17 -O2 -g -gdwarf-3 -fPIC $SANITIZER_FLAGS -I"$d/src/lib/include" -I"$d/src/thirdparty" -c "$d/src/lib/$f.cpp" -o $f.o; done \
 && ar rcs "$d/lib/libmotioncam_decoder.a" Decoder.o RawData.o \
 && cd / && rm -rf /tmp/dep-build /tmp/mc.tgz && chmod -R a+rX "$d"
USER mayhem

# Source enters from the build CONTEXT (the CI checkout): the FULL repo (incl. .git
# history) is copied to /mayhem as `mayhem`; build.sh builds in place.
USER mayhem
WORKDIR /mayhem
COPY --chown=2000:2000 . /mayhem

# Anything a Dockerfile step materializes into the tree (downloaded fixtures, generated headers,
# vendored deps) MUST be committed or (re)created by build.sh: rlenv's patch grader runs
# `git clean -ffdX` before every graded build, so a gitignored, untracked file is gone by then and
# every honest patch scores zero (SPEC §6.2 item 16; verify-repo.sh checks it).
#
# OPTIONAL compile-cache pre-fill (SPEC §6.2 item 18). Bases minted with /opt/mayhem/ccache/prefill
# run the build under rlenv's pinned ccache, so the patch grader's first (otherwise cold) rebuild is
# warm — this is what keeps large C/C++ targets inside the build time limit. Older bases fall back to
# the plain build; a missing or stale pre-fill only costs a cold cache. Never enable ccache in
# build.sh or via ENV/PATH, and keep the compiler resolving by name (CC=clang) or nothing is cached.
RUN if [ -x /opt/mayhem/ccache/prefill ]; then /opt/mayhem/ccache/prefill bash mayhem/build.sh; \
    else bash mayhem/build.sh; fi

# Run the project's functional tests at build time IF the repo ships them (mayhem/test.sh is
# optional — omit it only when the repo has no tests meaningful for RL). A failing suite fails the
# image build, so the commit image is guaranteed to build AND pass its own tests.
RUN if [ -f mayhem/test.sh ]; then bash mayhem/test.sh; else echo "no mayhem/test.sh — repo ships no functional tests"; fi

LABEL org.opencontainers.image.source="${REPO_URL}" \
      org.opencontainers.image.revision="${COMMIT}" \
      rlenv.tier="commit" \
      rlenv.source_date_epoch="${SOURCE_DATE_EPOCH}" \
      rlenv.user="mayhem"

USER mayhem
WORKDIR /mayhem
