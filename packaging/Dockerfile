# Old base => old glibc (2.35) => the AppImage runs on most distros from 2022 on.
FROM ubuntu:22.04
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
      build-essential pkg-config curl ca-certificates file git \
      meson ninja-build libgtk-4-dev libwayland-dev wayland-protocols \
      librsvg2-common libgdk-pixbuf2.0-bin gnome-themes-extra \
      wl-clipboard desktop-file-utils patchelf \
    && rm -rf /var/lib/apt/lists/*

# gtk4-layer-shell is not packaged in 22.04 -> build from source
RUN git clone --depth 1 --branch v1.0.4 https://github.com/wmww/gtk4-layer-shell /tmp/gls \
    && cd /tmp/gls \
    && meson setup build --prefix=/usr -Dexamples=false -Ddocs=false -Dtests=false \
         -Dintrospection=false -Dvapi=false \
    && ninja -C build install && rm -rf /tmp/gls

RUN curl -sSf https://sh.rustup.rs | sh -s -- -y --profile minimal
ENV PATH=/root/.cargo/bin:$PATH

RUN cd /usr/local/bin \
    && curl -sSLo linuxdeploy https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage \
    && curl -sSLo linuxdeploy-plugin-appimage https://github.com/linuxdeploy/linuxdeploy-plugin-appimage/releases/download/continuous/linuxdeploy-plugin-appimage-x86_64.AppImage \
    && curl -sSLo linuxdeploy-plugin-gtk.sh https://raw.githubusercontent.com/linuxdeploy/linuxdeploy-plugin-gtk/master/linuxdeploy-plugin-gtk.sh \
    && chmod +x linuxdeploy*
ENV APPIMAGE_EXTRACT_AND_RUN=1
WORKDIR /src
