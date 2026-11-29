#!/bin/sh
# Runs inside the container (see build-appimage.sh)
set -eu
export CARGO_TARGET_DIR=/src/target/appimage
cargo build --release --locked
rm -rf /tmp/AppDir && mkdir -p /tmp/AppDir/usr/bin
cp "$(command -v wl-copy)" /tmp/AppDir/usr/bin/
cp -r /src/packaging/apprun-hooks /tmp/AppDir/
cd /tmp
export DEPLOY_GTK_VERSION=4 OUTPUT=emoji-pick-me.AppImage
linuxdeploy --appdir AppDir \
  -e "$CARGO_TARGET_DIR/release/emoji-pick-me" \
  -e AppDir/usr/bin/wl-copy \
  -d /src/packaging/emoji-pick-me.desktop \
  -i /src/packaging/emoji-pick-me.svg \
  --plugin gtk
# the app never prints; the CUPS backend drags in host libcolord and warns on newer distros
rm -rf AppDir/usr/lib/gtk-4.0/*/printbackends
linuxdeploy --appdir AppDir --output appimage
mkdir -p /src/dist
install -m755 emoji-pick-me.AppImage /src/dist/emoji-pick-me
