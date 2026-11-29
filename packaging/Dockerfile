# Old base => old glibc (2.35) => the binary runs on most distros from 2022 on.
FROM ubuntu:22.04
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
      build-essential pkg-config libwayland-dev libxkbcommon-dev libegl-dev libgles-dev \
      zlib1g-dev \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /src
