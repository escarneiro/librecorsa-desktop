#!/bin/bash
# Runs in the container (build.sh starts it): /source is the repository as committed, /out where the AppImage goes and
# /work the build's folder. With "test" the test suites too, before anything is packed.
set -euo pipefail
source /opt/rh/gcc-toolset-15/enable
QT=/opt/qt/6.12.1/gcc_64
APP=io.github.escarneiro.LibreCorsaDesktop
VERSION=${VERSION:?}
export LD_LIBRARY_PATH=$QT/lib:/usr/local/lib64

cmake -S /source/native -B /work/build -G Ninja -DLCD_CONVERTER=/out/converter -DLCD_SHIPPED=/out/shipped -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX=/usr \
    -DCMAKE_PREFIX_PATH="$QT;/usr/local" -DBUILD_TESTING=$([ "${1:-}" = test ] && echo ON || echo OFF)
ninja -C /work/build -j"${JOBS:-4}"
if [ "${1:-}" = test ]; then ctest --test-dir /work/build --output-on-failure -j3; fi

DIR=/work/AppDir
rm -rf "$DIR"
DESTDIR=$DIR cmake --install /work/build
cp -r /usr/local/share/licenses/. "$DIR/usr/share/licenses/"
strip "$DIR/usr/bin/librecorsa-desktop"

# Qt's plugins and QML modules, which no program links to. linuxdeploy then brings the libraries of all of them
mkdir -p "$DIR/usr/plugins" "$DIR/usr/qml/QtQuick" "$DIR/usr/qml/QtQml"
for p in platforms platformthemes/libqxdgdesktopportal.so platforminputcontexts xcbglintegrations egldeviceintegrations \
    wayland-shell-integration wayland-graphics-integration-client wayland-decoration-client imageformats iconengines tls \
    multimedia/libffmpegmediaplugin.so; do
    [ -e "$QT/plugins/$p" ] || { echo "no Qt plugin $p" >&2; continue; }
    mkdir -p "$DIR/usr/plugins/$(dirname "$p")"
    cp -r "$QT/plugins/$p" "$DIR/usr/plugins/$(dirname "$p")/"
done
# Only what a window of a desktop can use
find "$DIR/usr/plugins/platforms" -name '*.so' ! -name 'libqxcb.so' ! -name 'libqwayland*.so' ! -name 'libqoffscreen.so' -delete
cp -r "$QT/qml/." "$DIR/usr/qml/"
rm -rf "$DIR"/usr/qml/{QtTest,Qt/labs/{animation,assetdownloader,platform,sharedimage,synchronizer,wavefrontmesh},QtWayland} \
    "$DIR"/usr/qml/QtQuick/Controls/{FluentWinUI3,Imagine,Material,Universal,designer} \
    "$DIR"/usr/qml/QtQuick/{Dialogs,Pdf,VectorImage,LocalStorage,Particles}
find "$DIR/usr/qml" -name '*.debug' -delete

libs=()
while IFS= read -r f; do libs+=(--deploy-deps-only "$f"); done < <(find "$DIR/usr/plugins" "$DIR/usr/qml" -name '*.so' -printf '%h\n' | sort -u)
# Not with its own strip, which is older than some of the libraries and can break them
NO_STRIP=1 /opt/tools/linuxdeploy --appdir "$DIR" --executable "$DIR/usr/bin/librecorsa-desktop" \
    --desktop-file "$DIR/usr/share/applications/$APP.desktop" \
    --icon-file "$DIR/usr/share/icons/hicolor/512x512/apps/$APP.png" "${libs[@]}"
# linuxdeploy breaks the libraries built here as it writes the search path into them (the program then ends before it
# begins). Those that were built: SDL's don't need the path, as the program has loaded SDL by its own, libarchive has it
for l in libSDL3.so.0 libSDL3_sound.so.0 libarchive.so.13; do
    cp --remove-destination "$(realpath "/usr/local/lib64/$l")" "$DIR/usr/lib/$l"
    strip --strip-unneeded "$DIR/usr/lib/$l"
done
printf '[Paths]\nPrefix = ..\nPlugins = plugins\nQmlImports = qml\n' > "$DIR/usr/bin/qt.conf"

# The licences of the libraries packed along, as their packages have them
ldconfig -p > /work/system-libraries
for lib in $(find "$DIR/usr/lib" -name '*.so*' -printf '%f\n'); do
    f=$(awk -v l="$lib" '$1 == l { print $NF; exit }' /work/system-libraries)
    [ -n "$f" ] && rpm -qf --qf '%{NAME}\n' "$(realpath "$f")" 2>/dev/null || true
done | grep -v ' ' | sort -u | while read -r package; do
    rpm -qL "$package" 2>/dev/null | while read -r l; do
        if [ -f "$l" ]; then install -Dm644 "$l" "$DIR/usr/share/licenses/$package/$(basename "$l")"; fi
    done
done

# Nothing may ask for a newer glibc or libstdc++ than Ubuntu 22.04's and Debian 12's
newest() { find "$DIR/usr" -type f \( -name '*.so*' -o -path '*/bin/*' \) -print0 | { xargs -0 objdump -T 2>/dev/null || true; } | grep -oE "\($1_[0-9.]+\)" | tr -d '()' | sort -Vu | tail -1; }
glibc=$(newest GLIBC); cxx=$(newest GLIBCXX)
echo "asks for $glibc and $cxx"
[ "$(printf '%s\n' "$glibc" GLIBC_2.35 | sort -V | tail -1)" = GLIBC_2.35 ]
[ "$(printf '%s\n' "$cxx" GLIBCXX_3.4.30 | sort -V | tail -1)" = GLIBCXX_3.4.30 ]

ARCH=x86_64 VERSION=$VERSION /opt/tools/appimagetool --no-appstream --runtime-file /opt/tools/runtime \
    "$DIR" "/out/LibreCorsaDesktop-$VERSION-x86_64.AppImage"

# It starts, with the libraries it brings and nothing of this container's Qt
env -u LD_LIBRARY_PATH "/out/LibreCorsaDesktop-$VERSION-x86_64.AppImage" -platform offscreen --version
