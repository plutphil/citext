FROM debian:bookworm-slim

ENV DEBIAN_FRONTEND=noninteractive
ENV PROJECT_DIR=/workspace
ENV BUILD_ROOT=/workspace/build-docker
WORKDIR /workspace

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        build-essential \
        cmake \
        ninja-build \
        pkg-config \
        libfreetype-dev \
        libx11-dev \
        libxext-dev \
        libgl1-mesa-dev \
        libsdl2-dev \
        libglfw3-dev \
        libcairo2-dev \
        curl \
        ca-certificates \
        xz-utils \
        gcc-mingw-w64-x86-64 \
        g++-mingw-w64-x86-64 \
        binutils-mingw-w64-x86-64 \
    && rm -rf /var/lib/apt/lists/*

COPY scripts/build-all.sh /usr/local/bin/build-all
ENTRYPOINT ["/usr/local/bin/build-all"]