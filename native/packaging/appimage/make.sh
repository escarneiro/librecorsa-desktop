#!/bin/bash
# Runs in the container (build.sh starts it): /source is the repository as committed, /out where the AppImage goes and
# /work the build's folder. With "test" the test suites too, before anything is packed.
set -euo pipefail
source /opt/rh/gcc-toolset-15/enable
QT=/opt/qt/6.12.1/gcc_64
APP=io.github.escarneiro.LibreCorsaDesktop
VERSION=${VERSION:?}
export LD_LIBRARY_PATH=$QT/lib:/usr/local/lib64

cmake -S /source/native -B /work/build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX=/usr \
    -DCMAKE_PREFIX_PATH="$QT;/usr/local" -DBUILD_TESTING=$([ "${1:-}" = test ] && echo ON || echo OFF)
ninja -C /work/build -j"${JOBS:-4}"
if [ "${1:-}" = test ]; then ctest --test-dir /work/build --output-on-failure -j3; fi

DIR=/work/AppDir
rm -rf "$DIR"
DESTDIR=$DIR cmake --install /work/build
cp -r /usr/local/share/licenses/. "$DIR/usr/share/licenses/"

# Qt's plugins and QML modules, which no program links to. linuxdeploy then brings the libraries of all of them
mkdir -p "$DIR/usr/plugins" "$DIR/usr/qml/QtQuick" "$DIR/usr/qml/QtQml"
for p in platforms platformthemes/libqxdgdesktopportal.so platforminputcontexts xcbglintegrations egldeviceintegrations \
    wayland-shell-integration wayland-graphics-integration-client wayland-decoration-client imageformats iconengines tls; do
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
/opt/tools/linuxdeploy --appdir "$DIR" --executable "$DIR/usr/bin/librecorsa-desktop" \
    --desktop-file "$DIR/usr/share/applications/$APP.desktop" \
    --icon-file "$DIR/usr/share/icons/hicolor/512x512/apps/$APP.png" "${libs[@]}"
printf '[Paths]\nPrefix = ..\nPlugins = plugins\nQmlImports = qml\n' > "$DIR/usr/bin/qt.conf"

# The licences of the libraries packed along, as their packages have them
for lib in $(find "$DIR/usr/lib" -name '*.so*' -printf '%f\n'); do
    f=$(ldconfig -p | awk -v l="$lib" '$1 == l { print $NF; exit }')
    [ -n "$f" ] && rpm -qf --qf '%{NAME}\n' "$(realpath "$f")" 2>/dev/null || true
done | sort -u | while read -r package; do
    rpm -qL "$package" 2>/dev/null | while read -r l; do
        if [ -f "$l" ]; then install -Dm644 "$l" "$DIR/usr/share/licenses/$package/$(basename "$l")"; fi
    done
done

# Nothing may ask for a newer glibc or libstdc++ than Ubuntu 22.04's and Debian 12's
newest() { find "$DIR/usr" -type f \( -name '*.so*' -o -path '*/bin/*' \) -exec objdump -T {} + 2>/dev/null | grep -oE "\($1_[0-9.]+\)" | tr -d '()' | sort -Vu | tail -1; }
glibc=$(newest GLIBC); cxx=$(newest GLIBCXX)
echo "asks for $glibc and $cxx"
[ "$(printf '%s\n' "$glibc" GLIBC_2.35 | sort -V | tail -1)" = GLIBC_2.35 ]
[ "$(printf '%s\n' "$cxx" GLIBCXX_3.4.30 | sort -V | tail -1)" = GLIBCXX_3.4.30 ]

ARCH=x86_64 VERSION=$VERSION /opt/tools/appimagetool --no-appstream --runtime-file /opt/tools/runtime \
    "$DIR" "/out/LibreCorsaDesktop-$VERSION-x86_64.AppImage"
