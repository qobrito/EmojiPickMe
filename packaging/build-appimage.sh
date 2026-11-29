#!/bin/sh
# Builds dist/emoji-pick-me (an AppImage) and dist/emoji-pick-me-<ver>-x86_64.tar.gz
set -eu
cd "$(dirname "$0")/.."
docker build -t emoji-pick-me-builder packaging
docker run --rm -v "$PWD:/src" -v emoji-pick-me-cargo:/root/.cargo/registry \
  emoji-pick-me-builder sh /src/packaging/build-inside.sh
fix_owner() { docker run --rm -v "$PWD:/src" emoji-pick-me-builder chown -R "$(id -u):$(id -g)" /src/dist /src/target/appimage; }
fix_owner
ver=$(sed -n 's/^version = "\(.*\)"/\1/p' Cargo.toml | head -1)
tar -C dist -czf "dist/emoji-pick-me-$ver-x86_64.tar.gz" emoji-pick-me
ls -lh dist
