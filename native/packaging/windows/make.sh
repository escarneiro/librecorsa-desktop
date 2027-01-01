#!/bin/bash
# Runs in the container (build.sh starts it): /source is the repository as committed, /out where the zip goes and /work
# the build's folder. With "test" the test programs are built too and run in Wine
set -euo pipefail
VERSION=${VERSION:?}
ROOT=/usr/x86_64-w64-mingw32/sys-root/mingw
NAME=LibreCorsaDesktop-$VERSION-windows-x86_64

mingw64-cmake -S /source/native -B /work/build -G Ninja -DLCD_CONVERTER=/out/converter -DLCD_SHIPPED=/out/shipped -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF \
    -DQT_HOST_PATH=/usr -DCMAKE_INSTALL_PREFIX=/app -DCMAKE_INSTALL_BINDIR=. -DCMAKE_INSTALL_DATADIR=share \
    -DLCD_LICENCE_DIR=licences -DBUILD_TESTING=$([ "${1:-}" = test ] && echo ON || echo OFF)
ninja -C /work/build -j"${JOBS:-4}"

DIR=/work/$NAME
rm -rf "$DIR"
rm -rf /work/installed
DESTDIR=/work/installed cmake --install /work/build
mv /work/installed/app "$DIR"
cp -r /usr/local/share/licenses/. "$DIR/licences/"
x86_64-w64-mingw32-strip "$DIR/librecorsa-desktop.exe"

# Qt's plugins and QML modules, which no program links to, then the libraries of all of them
for p in platforms imageformats iconengines tls; do
    if [ -d "$ROOT/lib/qt6/plugins/$p" ]; then mkdir -p "$DIR/plugins"; cp -r "$ROOT/lib/qt6/plugins/$p" "$DIR/plugins/"; fi
done
mkdir -p "$DIR/qml"
cp -r "$ROOT"/lib/qt6/qml/{QtQuick,QtQml} "$DIR/qml/"
rm -rf "$DIR"/qml/QtQuick/Controls/{FluentWinUI3,Imagine,Material,Universal,designer} \
    "$DIR"/qml/QtQuick/{Dialogs,Pdf,VectorImage,LocalStorage,Particles}
# Text drawn by FreeType as on Linux: Windows' own way doesn't know variable fonts from memory
printf '[Paths]\nPrefix = .\nPlugins = plugins\nQmlImports = qml\n[Platforms]\nWindowsArguments = fontengine=freetype\n' > "$DIR/qt.conf"
missing=
while :; do
    more=
    for dll in $(find "$DIR" \( -name '*.dll' -o -name '*.exe' \) -exec x86_64-w64-mingw32-objdump -p {} + |
        awk '/DLL Name:/ { print $3 }' | sort -u); do
        if [ -f "$ROOT/bin/$dll" ] && [ ! -f "$DIR/$dll" ] && [ "$dll" != vulkan-1.dll ]; then
            cp "$ROOT/bin/$dll" "$DIR/"
            more=1
        fi
    done
    [ -n "$more" ] || break
done
# The graphics card's driver brings Vulkan's own
rm -f "$DIR/vulkan-1.dll"

# The licences of the libraries packed along, as their packages have them
for dll in "$DIR"/*.dll; do rpm -qf --qf '%{NAME}\n' "$ROOT/bin/$(basename "$dll")" || true; done | grep -v ' ' | sort -u | while read -r package; do
    rpm -qL "$package" | while read -r l; do
        if [ -f "$l" ]; then install -Dm644 "$l" "$DIR/licences/$package/$(basename "$l")"; fi
    done
done

# OpenSSL's package has its licence among the documents, which the container leaves out: the same one from Fedora's own
install -Dm644 /usr/share/licenses/openssl-libs/LICENSE.txt "$DIR/licences/mingw64-openssl/LICENSE.txt"

(cd /work && rm -f "/out/$NAME.zip" && zip -qr9 "/out/$NAME.zip" "$NAME")
