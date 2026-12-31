#!/bin/bash
# build.sh [test]: the AppImage of what is committed, into native/build/appimage/. Needs Node.js with the repository's
# npm packages (npm ci --ignore-scripts), Docker, 5 GB for the
# environment and, the first time, a quarter of an hour. "test" runs the test suites in the environment first
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../.." && pwd)
out=$repo/native/build/appimage
version=$(sed -n 's/^project(.* VERSION \([0-9.]*\) .*/\1/p' "$repo/native/CMakeLists.txt")
docker build -t librecorsa-appimage - < "$here/Dockerfile"
rm -rf "$out/source"
mkdir -p "$out/source" "$out/work"
git -C "$repo" archive HEAD | tar -x -C "$out/source"
# The converter for other games' content, from the same commit's tools and this repository's npm packages
ln -s "$repo/node_modules" "$out/source/node_modules"
# The cars and circuits that come with the game aren't in git: from def-content/shipped (packaging/content/pack.py)
python3 "$repo/native/packaging/content/pack.py" --copy "$out/shipped"
rm -rf "$out/converter"
node "$out/source/native/converter/bundle.mjs" "$out/converter"
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/work -e VERSION="$version" -e JOBS="${JOBS:-6}" \
    --memory "${MEMORY:-9g}" -v "$out/source:/source:ro" -v "$out/work:/work" -v "$out:/out" \
    librecorsa-appimage bash /source/native/packaging/appimage/make.sh "$@"
ls -l "$out"/*.AppImage
