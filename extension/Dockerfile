# syntax=docker/dockerfile:1
# Copyright 2026 ETF2L Contributors, Dave
#
# Builds the tf2director extension (32-bit and 64-bit) with the director
# library of core/ and yyjson of vendor/yyjson/, with the shared extension
# toolchain, and tests its natives: the natives' test build (the same
# SourceMod layer, loaded without Metamod:Source, its traces through an open
# world) runs the SourcePawn tests of extension/tests/ with sm-runner's
# smrunner on both architectures. The stage "tests" runs them; the stage
# "dist" holds the files to install. Build the shared images (the workspace's
# server/ directory) and sm-runner's image first, and build from the project
# root.

ARG TOOLCHAIN_IMAGE=tf2-dev/ext-toolchain:latest
ARG SERVER_IMAGE=tf2-dev/server:latest
ARG RUNNER_IMAGE=tf2-sm-runner:latest

# ---------------------------------------------------------------- extension
# The extension and the natives' test build, for x86 and x86_64.
FROM ${TOOLCHAIN_IMAGE} AS extension-build

COPY core/ /build/sm-tf2-director/core/
COPY vendor/yyjson/ /build/sm-tf2-director/vendor/yyjson/
COPY extension/ /build/sm-tf2-director/extension/
WORKDIR /build/tf2director-build
RUN /opt/ambuild/bin/python /build/sm-tf2-director/extension/configure.py --enable-optimize --targets=x86,x86_64 \
      --hl2sdk-root=/build --sm-path=/build/sourcemod --mms-path=/build/metamod \
 && /opt/ambuild/bin/ambuild \
 && mkdir -p /out/extensions/x64 /out/natives-test/x64 \
 && strip --strip-debug -o /out/extensions/tf2director.ext.2.tf2.so \
      tf2director.ext.2.tf2/linux-x86/tf2director.ext.2.tf2.so \
 && strip --strip-debug -o /out/extensions/x64/tf2director.ext.2.tf2.so \
      tf2director.ext.2.tf2/linux-x86_64/tf2director.ext.2.tf2.so \
 && cp tf2director-natives-test/linux-x86/tf2director-natives-test.so /out/natives-test/tf2director.ext.so \
 && cp tf2director-natives-test/linux-x86_64/tf2director-natives-test.so /out/natives-test/x64/tf2director.ext.so

# ------------------------------------------------------------------ plugins
# The SourcePawn tests, compiled with the server image's spcomp against
# tf2director.inc and smrunner's include.
FROM ${RUNNER_IMAGE} AS runner
FROM ${SERVER_IMAGE} AS plugin-build

ARG SM_DIR=/home/tf2/server/tf/addons/sourcemod
COPY --chown=tf2 extension/scripting/include/ ${SM_DIR}/scripting/tf2director/include/
COPY --from=runner --chown=tf2 /opt/smrunner/share/include/ ${SM_DIR}/scripting/tf2director/runner/
COPY --chown=tf2 extension/tests/ ${SM_DIR}/scripting/tf2director/tests/
RUN cd ${SM_DIR}/scripting \
 && mkdir -p /tmp/out/tests \
 && for source in tf2director/tests/*.sp; do \
      ./spcomp -i include -i tf2director/include -i tf2director/runner -i tf2director/tests/include -E "${source}" \
        -o "/tmp/out/tests/$(basename "${source}" .sp).smx" || exit 1; \
    done

# -------------------------------------------------------------------- tests
# The natives' tests on the 32-bit and the 64-bit test build, and a plugin
# that includes tf2director.inc with the extension optional, loaded without
# the extension.
FROM ${TOOLCHAIN_IMAGE} AS tests

COPY --from=runner /opt/smrunner/ /opt/smrunner/
COPY --from=extension-build /out/natives-test/ /work/extensions/
COPY --from=plugin-build /tmp/out/ /work/
WORKDIR /work
RUN for runner in smrunner smrunner64; do \
      echo "== ${runner}" \
      && /opt/smrunner/bin/${runner} test tests/test_boundary.smx tests/test_map_and_stores.smx \
           tests/test_director.smx --extensions extensions \
           --plugin tests/tf2director_skewed.smx --plugin tests/tf2director_driver.smx \
      && /opt/smrunner/bin/${runner} test tests/test_optional.smx --plugin tests/tf2director_optional.smx \
      || exit 1; \
    done \
 && touch /work/passed

# --------------------------------------------------------------------- dist
# The installed files below addons/sourcemod/
# of a game server, for one rsync.
FROM scratch AS dist

COPY --from=extension-build /out/extensions/ /extensions/
COPY extension/scripting/include/ /scripting/include/
