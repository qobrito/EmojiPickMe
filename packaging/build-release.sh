#!/bin/sh
# Builds dist/emoji-pick-me-<version>-x86_64: one executable that only needs
# the libraries every Wayland desktop has (libwayland, libEGL, libGLESv2,
# libxkbcommon, zlib) and glibc >= 2.35.
set -eu
cd "$(dirname "$0")/.."
ver=$(sed -n 's/^VERSION := //p' Makefile)
docker build -t emoji-pick-me-builder packaging
# build in a copy, so the host's build/ (other glibc) is not mixed in
docker run --rm -v "$PWD:/src:ro" -v "$PWD/dist:/out" emoji-pick-me-builder sh -c '
    set -e
    cp -r /src /tmp/w && cd /tmp/w && rm -rf build emoji-pick-me
    make -j"$(nproc)" CFLAGS="-O2"
    strip emoji-pick-me
    install -m755 emoji-pick-me "/out/emoji-pick-me-'"$ver"'-x86_64"
    chown -R '"$(id -u):$(id -g)"' /out'
ls -lh dist
