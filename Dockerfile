# Compiles the engine, and gets the game's files ready for the card. ./build
# makes this image by itself.
#
# Debian 12's glibc 2.36 matches the Flip's own system. Anything newer would
# make programs that don't start there.
FROM debian:bookworm-slim@sha256:8fc23199a66929a35c183c2592c022cd5a99f07fd512fc0e1b9cee4b7329fe2c

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential cmake ninja-build ccache pkg-config git \
    ca-certificates curl xz-utils \
    innoextract p7zip-full unzip python3 \
    libsdl2-2.0-0 libgl1-mesa-dri xvfb xauth \
 && rm -rf /var/lib/apt/lists/*

# Usage: download ADDRESS SHA-256 FILE
RUN printf '%s\n' '#!/bin/sh' 'set -e' \
      'curl -fsSL --retry 3 -o "$3" "$1"' \
      'echo "$2  $3" | sha256sum -c --quiet' > /usr/local/bin/download \
 && chmod +x /usr/local/bin/download

WORKDIR /deps

# The versions the engine asks for in its third_party folder.
RUN download https://github.com/libsdl-org/SDL_mixer/releases/download/release-3.2.2/SDL3_mixer-3.2.2.tar.gz \
      cdb6d2a9f01bb3c1b98c957ee12109dd6ec1a1157682c9bc8523b0fe8ab2da1e mixer.tar.gz \
 && mkdir sdl3_mixer && tar xf mixer.tar.gz -C sdl3_mixer --strip-components=1 && rm mixer.tar.gz

RUN download https://github.com/madler/zlib/releases/download/v1.3.2/zlib-1.3.2.tar.gz \
      bb329a0a2cd0274d05519d61c667c062e06990d72e125ee2dfa8de64f0119d16 zlib.tar.gz \
 && mkdir zlib && tar xf zlib.tar.gz -C zlib --strip-components=1 && rm zlib.tar.gz

# Version 1.9.1 has no download of its own. The commit's name is its checksum.
RUN git init -q fpattern && cd fpattern \
 && git fetch -q --depth 1 https://github.com/alexbatalov/fpattern 992b9685380ebb6bfd037856ececec1da2e3742e \
 && git checkout -q FETCH_HEAD

# SDL's source is for building the original engine, which has SDL inside.
RUN download https://github.com/libsdl-org/SDL/releases/download/release-3.4.8/SDL3-3.4.8.tar.gz \
      e9fff7467fb60f037e6708da18b25560649e4c63edc2a69bb871b960d9cbfbba sdl.tar.gz \
 && mkdir sdl3_source && tar xf sdl.tar.gz -C sdl3_source --strip-components=1 && rm sdl.tar.gz

# Our engine uses PortMaster's build of SDL instead. It draws through the SDL2
# that's on the Flip, which is the only one that can open its screen.
RUN mkdir -p sdl3/lib && cp -R sdl3_source/include sdl3/ \
 && download https://raw.githubusercontent.com/PortsMaster/PortMaster-New/2fba23b658625079b3569827326df7e4396b60ee/ports/arcanumce/arcanumce/libs.aarch64/libSDL3.so.0 \
      de3e1a4dbc4206ba391ffb41b2d7cc9fdc304eb03e6d6e6c0886f0c173e71e3a sdl3/lib/libSDL3.so.0

# FFmpeg plays the movies. This has only what Arcanum's need, and nothing under
# the GPL. The source stays, because whoever passes the libraries on has to
# pass that on as well.
RUN download https://ffmpeg.org/releases/ffmpeg-6.1.4.tar.xz \
      a231e3d5742c44b1cdaebfb98ad7b6200d12763e0b6db9e1e2c5891f2c083a18 ffmpeg-6.1.4.tar.xz \
 && mkdir /tmp/ffmpeg && tar xf ffmpeg-6.1.4.tar.xz -C /tmp/ffmpeg --strip-components=1 \
 && cd /tmp/ffmpeg \
 && ./configure --prefix=/deps/ffmpeg --disable-everything --disable-autodetect \
      --disable-network --disable-programs --disable-doc --disable-debug \
      --disable-static --enable-shared --disable-avdevice --disable-postproc --disable-avfilter \
      --disable-swresample --disable-swscale \
      --enable-decoder=bink,binkaudio_dct,binkaudio_rdft --enable-demuxer=bink \
      --enable-protocol=file --extra-cflags=-march=armv8-a \
 && make -j4 && make install && rm -rf /tmp/ffmpeg
