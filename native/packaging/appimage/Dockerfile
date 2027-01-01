# Where the AppImage is built: AlmaLinux 9, whose glibc (2.34) is older than that of the systems it is meant for, with
# Qt's own builds and the libraries AlmaLinux lacks or has too old (its libarchive reads few RAR 4 archives). The versions are the Flatpak's
FROM almalinux:9

# (A mirror that is too slow is left for another)
RUN printf 'minrate=200k\ntimeout=15\n' >> /etc/dnf/dnf.conf && dnf -y install epel-release dnf-plugins-core && dnf config-manager --set-enabled crb && dnf -y install \
        gcc-toolset-15-gcc-c++ cmake ninja-build git patchelf file python3-pip pkgconf-pkg-config \
        vulkan-headers vulkan-loader-devel glslang glslang-devel spirv-tools \
        libva libicu-devel libwebp-devel libzstd-devel zlib-devel xz-devel bzip2-devel libvorbis-devel opusfile-devel \
        libX11-devel libXext-devel libXrandr-devel libXcursor-devel libXfixes-devel libXi-devel libXScrnSaver-devel \
        libXtst-devel libxkbcommon-devel libxkbcommon-x11-devel wayland-devel wayland-protocols-devel libdecor-devel \
        mesa-libEGL-devel mesa-libGL-devel mesa-libgbm-devel libdrm-devel alsa-lib-devel pulseaudio-libs-devel \
        pipewire-devel openssl-devel dbus-devel systemd-devel fontconfig-devel freetype-devel glib2-devel \
        xcb-util-cursor xcb-util-wm xcb-util-keysyms xcb-util-image xcb-util-renderutil \
    && dnf clean all

RUN pip3 install aqtinstall==3.3.0 \
    && python3 -m aqt install-qt linux desktop 6.12.1 linux_gcc_64 --outputdir /opt/qt -m qtshadertools qtimageformats qtmultimedia \
        --archives icu qtbase qtdeclarative qtwayland qtsvg qtshadertools qtimageformats qtmultimedia

RUN source /opt/rh/gcc-toolset-15/enable && mkdir /src && cd /src \
    && fetch() { git init -q "$1" && git -C "$1" fetch -q --depth 1 "$2" "$3" && git -C "$1" checkout -q FETCH_HEAD; } \
    && build() { cmake -S "$1" -B "$1/out" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr/local \
        -DCMAKE_INSTALL_LIBDIR=lib64 "${@:2}" && ninja -C "$1/out" install; } \
    && fetch sdl https://github.com/libsdl-org/SDL.git f00dc919ca35b9756316e86c4777392de442f9b2 \
    && build sdl -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_STATIC=OFF \
    && fetch sdlsound https://github.com/icculus/SDL_sound.git 49b3fad05c70c4f0eeb2a10055dee7a633d86cda \
    && build sdlsound -DSDLSOUND_BUILD_STATIC=OFF -DSDLSOUND_BUILD_TEST=OFF -DSDLSOUND_BUILD_DOCS=OFF \
        -DSDLSOUND_DECODER_AIFF=OFF -DSDLSOUND_DECODER_AU=OFF -DSDLSOUND_DECODER_VOC=OFF -DSDLSOUND_DECODER_RAW=OFF -DSDLSOUND_DECODER_SHN=OFF -DSDLSOUND_DECODER_MODPLUG=OFF \
    && fetch libarchive https://github.com/libarchive/libarchive.git 0c48412be2d94afe1859a807ea7896a18d8900bd \
    && build libarchive -DCMAKE_INSTALL_RPATH='$ORIGIN' -DENABLE_TEST=OFF -DENABLE_TAR=OFF -DENABLE_CPIO=OFF -DENABLE_CAT=OFF -DENABLE_UNZIP=OFF -DENABLE_WERROR=OFF \
        -DENABLE_OPENSSL=OFF -DENABLE_NETTLE=OFF -DENABLE_CNG=OFF -DENABLE_LIBXML2=OFF -DENABLE_EXPAT=OFF -DENABLE_LZ4=OFF -DENABLE_LZO=OFF \
        -DENABLE_LIBB2=OFF -DENABLE_ACL=OFF -DENABLE_XATTR=OFF -DENABLE_PCREPOSIX=OFF -DENABLE_PCRE2POSIX=OFF \
    && fetch meshopt https://github.com/zeux/meshoptimizer.git 9d9890c73011d75920af614485296d1e03e95448 \
    && build meshopt -DMESHOPT_INSTALL=ON \
    && fetch json https://github.com/nlohmann/json.git 55f93686c01528224f448c19128836e7df245f72 \
    && build json -DJSON_BuildTests=OFF \
    && fetch stb https://github.com/nothings/stb.git 21866938dc8288aec83f31bb02e655a0d3847cd7 \
    && install -Dm644 stb/stb_image.h /usr/local/include/stb/stb_image.h \
    && for l in sdl/LICENSE.txt sdlsound/LICENSE.txt libarchive/COPYING meshopt/LICENSE.md json/LICENSE.MIT stb/LICENSE; do \
        install -Dm644 $l /usr/local/share/licenses/${l%%/*}/$(basename $l); done \
    && rm -rf /src

# The tools that put the libraries together and pack them
RUN mkdir /opt/tools && cd /opt/tools \
    && get() { curl -fsSL -o "$1" "https://github.com/$2" && echo "$3  $1" | sha256sum -c && chmod +x "$1"; } \
    && get linuxdeploy linuxdeploy/linuxdeploy/releases/download/1-alpha-20251107-1/linuxdeploy-x86_64.AppImage \
        c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d \
    && get appimagetool AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage \
        ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0 \
    && get runtime AppImage/type2-runtime/releases/download/20251108/runtime-x86_64 \
        2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d
ENV APPIMAGE_EXTRACT_AND_RUN=1 LD_LIBRARY_PATH=/usr/local/lib64 PKG_CONFIG_PATH=/usr/local/lib64/pkgconfig
