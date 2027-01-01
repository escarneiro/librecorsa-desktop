# Where the Windows build is made: Fedora, which packages GCC, Qt, SDL and the rest for Windows (MinGW-w64), beside the
# same Qt's own tools for the build. Its Qt Multimedia has no FFmpeg, without which the replay can't be saved as a video. Its libarchive is too old for most RAR 4 archives. meshoptimizer and SDL_sound, which it lacks, and the headers are the Flatpak's versions
FROM fedora:45

RUN dnf -y install --setopt=install_weak_deps=False \
        mingw64-gcc-c++ mingw64-winpthreads-static mingw64-qt6-qtbase mingw64-qt6-qtdeclarative \
        mingw64-qt6-qtshadertools mingw64-qt6-qtsvg mingw64-qt6-qtimageformats mingw64-SDL3 mingw64-vulkan-headers mingw64-vulkan-loader \
        mingw64-icu mingw64-libwebp mingw64-zstd mingw64-zlib mingw64-xz mingw64-bzip2 mingw64-libvorbis mingw64-opusfile mingw64-openssl \
        qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qtshadertools-devel glslang \
        cmake ninja-build git zip findutils woff2-tools \
    && dnf clean all

RUN mkdir /src && cd /src \
    && fetch() { git init -q "$1" && git -C "$1" fetch -q --depth 1 "$2" "$3" && git -C "$1" checkout -q FETCH_HEAD; } \
    && build() { mingw64-cmake -S "$1" -B "$1/out" -G Ninja -DCMAKE_BUILD_TYPE=Release "${@:2}" && ninja -C "$1/out" install; } \
    && fetch sdlsound https://github.com/icculus/SDL_sound.git 49b3fad05c70c4f0eeb2a10055dee7a633d86cda \
    && build sdlsound -DSDLSOUND_BUILD_STATIC=OFF -DSDLSOUND_BUILD_TEST=OFF -DSDLSOUND_BUILD_DOCS=OFF \
        -DSDLSOUND_DECODER_AIFF=OFF -DSDLSOUND_DECODER_AU=OFF -DSDLSOUND_DECODER_VOC=OFF -DSDLSOUND_DECODER_RAW=OFF -DSDLSOUND_DECODER_SHN=OFF -DSDLSOUND_DECODER_MODPLUG=OFF \
    && fetch libarchive https://github.com/libarchive/libarchive.git 0c48412be2d94afe1859a807ea7896a18d8900bd \
    && build libarchive -DENABLE_TEST=OFF -DENABLE_TAR=OFF -DENABLE_CPIO=OFF -DENABLE_CAT=OFF -DENABLE_UNZIP=OFF -DENABLE_WERROR=OFF \
        -DENABLE_OPENSSL=OFF -DENABLE_NETTLE=OFF -DENABLE_CNG=OFF -DENABLE_LIBXML2=OFF -DENABLE_EXPAT=OFF -DENABLE_LZ4=OFF -DENABLE_LZO=OFF \
        -DENABLE_LIBB2=OFF -DENABLE_ACL=OFF -DENABLE_XATTR=OFF -DENABLE_PCREPOSIX=OFF -DENABLE_PCRE2POSIX=OFF \
    && fetch meshopt https://github.com/zeux/meshoptimizer.git 9d9890c73011d75920af614485296d1e03e95448 \
    && build meshopt -DMESHOPT_INSTALL=ON -DMESHOPT_BUILD_SHARED_LIBS=OFF \
    && fetch json https://github.com/nlohmann/json.git 55f93686c01528224f448c19128836e7df245f72 \
    && build json -DJSON_BuildTests=OFF \
    && fetch stb https://github.com/nothings/stb.git 21866938dc8288aec83f31bb02e655a0d3847cd7 \
    && install -Dm644 stb/stb_image.h /usr/x86_64-w64-mingw32/sys-root/mingw/include/stb/stb_image.h \
    && for l in sdlsound/LICENSE.txt libarchive/COPYING meshopt/LICENSE.md json/LICENSE.MIT stb/LICENSE; do \
        install -Dm644 $l /usr/local/share/licenses/${l%%/*}/$(basename $l); done \
    && rm -rf /src
