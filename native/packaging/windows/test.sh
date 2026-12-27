#!/bin/bash
# test.sh: runs the test programs that `build.sh test` made, in this computer's Wine, the longest one in parts beside
# each other. Needs Wine and bubblewrap: the tests look for the repository where the build had it, in /source.
# Those that compare with the web to the last bit fail where a power is taken: Windows' own `pow` rounds the last digit
# otherwise now and then. With one and the same `pow`, Linux and Windows gave the same numbers (2026-12-27)
set -euo pipefail
out=$(cd "$(dirname "$0")/../../.." && pwd)/native/build/windows
export WINEPREFIX=${WINEPREFIX:-$out/wine} WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml="
mkdir -p "$WINEPREFIX"
# All of Wine in there, as its server opens the files
if [ -z "${LCD_IN_SANDBOX:-}" ]; then
    top=()
    for d in /*; do if [ -L "$d" ]; then top+=(--symlink "$(readlink "$d")" "$d"); elif [ -d "$d" ]; then top+=(--dev-bind "$d" "$d"); fi; done
    exec bwrap "${top[@]}" --ro-bind "$out/source" /source --setenv LCD_IN_SANDBOX 1 --die-with-parent bash "$(realpath "$0")"
fi
wineboot -i >/dev/null 2>&1
cd "$out/work/build/tests"
for dll in "$out"/work/LibreCorsaDesktop-*/*.dll; do ln -sf "$dll" .; done
run() {
    local name=$1; shift
    if wine "$@" > "$out/work/test-$name.log" 2>&1
    then echo "$name passed: $(grep -a 'test cases' "$out/work/test-$name.log" | tr -s ' ')"
    else echo "$name FAILED"; fi
}
for t in lcd_tests lcd_sim_tests lcd_hud_tests lcd_audio_tests lcd_render_tests lcd_input_tests; do run $t $t.exe & done
wait
n=$(wine lcd_content_tests.exe -c 2>/dev/null | grep -aoE "[0-9]+" | tail -1)
parts=${PARTS:-10}
for ((i = 0; i < parts; i++)); do run content$i lcd_content_tests.exe -f=$((n * i / parts + 1)) -l=$((n * (i + 1) / parts)) & done
wait
