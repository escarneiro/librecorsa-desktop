# librecorsa-desktop: native code

The native port, in development. [PLAN.md](PLAN.md) has the design, what is done and the steps to come.

## Building

Needs CMake 3.25 or newer, Ninja, a C++20 compiler, and these libraries:

| Library | Used for | Licence | openSUSE package |
| :-- | :-- | :-- | :-- |
| [Qt](https://www.qt.io) 6.9 or newer, with Qt Quick and its Controls, and Qt Network | Window and interface; downloading cars and circuits | LGPL 3 | `qt6-gui-devel`, `qt6-network-devel`, `qt6-quick-devel`, `qt6-quickcontrols2-devel` |
| [SDL](https://libsdl.org) 3 | Wheels, gamepads, force feedback, sound | zlib | `SDL3-devel` |
| Qt Multimedia, with its FFmpeg plugin | Saving a stretch of the replay as a video. Optional: without it the replay has no "Export clip" | LGPL 3 | `qt6-multimedia-devel` |
| Vulkan headers and loader | 3D | Apache 2.0 | `vulkan-devel` |
| `glslangValidator` | Compiling the shaders, only while building | Mostly BSD | `glslang-devel` |
| [meshoptimizer](https://github.com/zeux/meshoptimizer) | Unpacking compressed 3D models, and plainer ones for cars far away | MIT | `meshoptimizer-devel` |
| [nlohmann/json](https://github.com/nlohmann/json) 3 | Reading JSON | MIT | `nlohmann_json-devel` |
| [stb_image](https://github.com/nothings/stb) | Reading JPEG and PNG pictures | Public domain or MIT | `stb-devel` |
| [ICU](https://icu.unicode.org) | Searching and sorting the car and circuit lists as the web version (and V8) does: accents folded, names in alphabetical order | Unicode licence | `libicu-devel` |
| [libwebp](https://chromium.googlesource.com/webm/libwebp) | Reading the WebP pictures of mod circuits | BSD 3-Clause | `libwebp-devel` |
| [Zstandard](https://facebook.github.io/zstd/) | Unpacking KTX2 pictures, with Basis Universal's transcoder in [third_party/](third_party/README.md) (openSUSE has no package of it) | BSD 3-Clause | `libzstd-devel` |
| [zlib](https://zlib.net) | Unpacking the .zip packages of mods | zlib | `zlib-devel` |
| [OpenSSL](https://openssl.org) 3 (libcrypto), or LibreSSL | Checking the content server's catalogue by its Ed25519 signature before anything is downloaded | Apache 2.0 (OpenSSL 3); ISC and others (LibreSSL) | `libopenssl-devel` |
| [libarchive](https://libarchive.org) 3.8 or newer | Unpacking .7z and .rar ones (older versions read few RAR 4 archives) | BSD 2-Clause | `libarchive-devel` |
| [libvorbis](https://xiph.org/vorbis/) (vorbisfile) | Reading the Ogg Vorbis sound banks of mod cars. Optional: without it those cars play the built-in engine sound, and the tests that need it are skipped | BSD 3-Clause | `libvorbis-devel` |
| [opusfile](https://opus-codec.org) | Reading the menus' sounds (Ogg Opus). Optional: without it Settings has no "Interface sound", and the tests that need it are skipped | BSD 3-Clause | `opusfile-devel` |
| [libdatachannel](https://libdatachannel.org) 0.25.1, with its libjuice, usrsctp and plog | Racing against other people: WebRTC and WebSocket. Not the system's: the build fetches it (`-DLCD_ONLINE=OFF` leaves it out). With openSUSE's, made to use libnice, the program ends now and then as somebody leaves | MPL 2.0; BSD 3-Clause (usrsctp), MIT (plog) | none, but `libopenssl-devel` for it |
| [SDL_sound](https://github.com/icculus/SDL_sound) 3 | Reading the player's own music (MP3, FLAC, Ogg Vorbis, WAV). Optional: without it there is no music | zlib | `SDL3_sound-devel` |

On openSUSE, all of it at once, with the layer that `--validate` and `--self-test` need:

```sh
sudo zypper install cmake ninja gcc-c++ clang qt6-gui-devel qt6-network-devel qt6-quick-devel qt6-quickcontrols2-devel qt6-multimedia-devel \
    SDL3-devel SDL3_sound-devel vulkan-devel glslang-devel vulkan-validationlayers \
    meshoptimizer-devel nlohmann_json-devel stb-devel libicu-devel libvorbis-devel opusfile-devel \
    libwebp-devel libzstd-devel zlib-devel libarchive-devel libopenssl-devel git
```

Without Qt, SDL and Vulkan, configure with `-DLCD_BUILD_APP=OFF`: that leaves the parts that need none of them, and
their tests. From this folder:

```sh
cmake --workflow --preset default   # configure, build and test
```

| Preset | What it is for |
| :-- | :-- |
| `default` | The system's own compiler, on any platform |
| `gcc`, `clang` | That compiler, with warnings as errors |
| `asan` | Memory errors and undefined behaviour (Clang) |
| `tsan` | Data races between threads (Clang) |

Each builds in `build/<preset>/`. Run `gcc`, `clang` and `asan` before committing.

## Packaging

`cmake --install build/<preset> --prefix <folder>` installs the program in `bin/`, the test car and circuit in
`share/librecorsa-desktop/`, the desktop entry, the AppStream data and the icon under the app ID
`io.github.escarneiro.LibreCorsaDesktop` (not the official game's, see [TRADEMARK.md](../TRADEMARK.md)), and the
licences in `share/licenses/librecorsa-desktop/` (`-DLCD_LICENCE_DIR` changes that). The installed program reads its
content from beside itself; run from its build folder, it reads it from the repository. The files are in
[packaging/](packaging/).

The AppImage, what the releases offer, is built by `packaging/appimage/build.sh` in Docker, from what is committed: on
AlmaLinux 9, whose glibc is old enough for Ubuntu 22.04 and Debian 12, with Qt's own builds. `build.sh test` runs the
test suites there first. It lands in `build/appimage/`.

Both take in the cars and circuits that come with the game from `def-content/shipped`, which isn't in the repository: they belong to
their authors. `packaging/content/pack.py` makes that folder from the authors' files, and without it the builds stop. A
program built with CMake alone has the test content only.

The Windows version is made on Linux too: `packaging/windows/build.sh` compiles it in Docker with Fedora's MinGW-w64
packages and packs a zip in `build/windows/`. After `build.sh test`, `packaging/windows/test.sh` runs the test suites in
Wine; the comparisons to the last bit fail there wherever Windows' `pow` rounds its last digit otherwise. It has not been
tried on a real Windows yet.

Releases are numbered `0.MINOR.PATCH`, from the `project()` line of `CMakeLists.txt`, and tagged `native-0.MINOR.PATCH`
(LibreCorsa's own tags are `v…`, `desktop-v…` and `launcher-v…`): new features raise MINOR, a release of fixes only PATCH.

The Flatpak, [packaging/flatpak/](packaging/flatpak/io.github.escarneiro.LibreCorsaDesktop.yml), runs on the KDE
runtime 6.11. Make the converter's bundle first: `node native/converter/bundle.mjs native/build/converter`. The runtime has Qt, Vulkan, glslang, ICU, libvorbis, opusfile, libwebp and Zstandard. It builds SDL_sound, and SDL 3.4.20 (the runtime has 3.2; wheels, gamepads and force
feedback were checked with 3.4), meshoptimizer 1.2, nlohmann/json 3.12.0 and stb_image from pinned commits, then the program from this repository **as committed** on the branch checked out:
commit first. It may use the screen, sound, graphics card, every device (gamepads, wheels and their force
feedback), read the home folder (cars and circuits given with `--car`, `--track` and `--mods`) and use the network (only the
Mods panel's converter does, when its tools are asked for); its settings are kept in
`~/.var/app/io.github.escarneiro.LibreCorsaDesktop/config/`. Once only:

```sh
flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo
flatpak install --user flathub org.flatpak.Builder org.kde.Sdk//6.11 org.kde.Platform//6.11
```

Then, from a folder outside the repository:

```sh
flatpak run org.flatpak.Builder --user --install --force-clean build-dir \
    <repository>/native/packaging/flatpak/io.github.escarneiro.LibreCorsaDesktop.yml
flatpak run io.github.escarneiro.LibreCorsaDesktop
```

`--repo=<folder>` instead of `--install` fills a Flatpak repository, and `flatpak build-bundle <folder>
librecorsa-desktop.flatpak io.github.escarneiro.LibreCorsaDesktop` makes one file of it to hand out. Packages have no
recorded lap, so the panel has no button to play one.

## Running

```sh
build/default/app/librecorsa-desktop
```

It needs a graphics card with Vulkan 1.3, and shows a car under a small panel for now: drag to look around it, and zoom
with the mouse wheel. `--car` drives another car this time: the id of a listed one (`mod:author.package/car`), or a GLB
model's file (inside a mod, next to its `mod.json`, with the body at the height its `physics.json` asks for; a model on
its own is shown but can't be driven). `--track` does the same for a circuit (an id such as `test_pad`, or a
`track_data.json`). `--view 0.65,0.2,8` (two angles in radians and metres away) keeps the camera still and hides the
panel, for pictures to compare, and `--braking` lights the car's brake lamps, `--dirt 0.8` makes it dirty; `--at 800` with it looks at the road 800 m round the lap. With `--player` or
`--autopilot` it looks at the driven car, and `--effects smoke,gravel` makes its rear tyres smoke, or `slide`, or puts all
four on `gravel`, `grass` or `paved` run-off, or its exhausts spit `flames`, where its mod has any. "Fly round the lap" in the panel follows the road.

The cars and circuits listed are those of the built-in content, of `mods` in the program's data folder
(`~/.local/share/librecorsa-desktop/mods/` on Linux, or the folder chosen in the Mods panel), and of any folder given with
`--mods FOLDER`. The web version's `public/mods/` isn't read. A car or circuit chosen is loaded on another thread while
the scene goes on, then swapped in between two frames, on the grid; the choice is kept in the settings
(`desktop.car`, `desktop.track`), and the next start drives it, or the defaults if it is gone. They are chosen in the
title screen's browsers (below); "Car: … — next" and "Circuit: … — next" in the test panel (`--dev`) go through them
in turn.

"Mods" on the title screen (`app/mods_model`) has two pages. **Installed** lists the packages, switches them off
(`desktop.modsOff` in the settings) and on, and removes them (to the system's trash). **Import** takes a .zip or a folder into
the player's own folder, checked as the web version checks it (`content/mod_store`, `content/zip_file`); in that folder every
package counts, whether or not an `_index.json` lists it, and another can be chosen in its place (`desktop.modFolder`).
Changes show after a restart, which the panel offers.

Import's third way converts another game's cars and circuits (`content/convertible` finds them, `app/converter` runs the
tools). The tools are upstream's own, `scripts/`, which `converter/bundle.mjs` packs into single files. The build does this
by itself when it finds Node.js and the repository's npm packages (`npm ci --ignore-scripts`); `-DLCD_CONVERTER=FOLDER` takes
a bundle made before, and with neither the panel says that this build has no converter. The player needs only Python 3.8
or later: `converter/prepare.py` fetches the rest, Node.js included, into `converter/` in the program's local data folder
(`~/.local/share/librecorsa-desktop/converter`, `%LOCALAPPDATA%\librecorsa-desktop\converter`). uv's version and checksums are
pinned there, the packages in `converter/requirements.txt` and the tools' own lists.

The self-test makes a package of copies of the built-in car and circuit (the copy a venue's second layout),
picks the layout, stars and unstars it and loads both through the browsers while driving, drives the copy (drawn
from a model of its own, the car's), and swaps back.
"Drive it yourself" starts the car's own physics, 500 steps a second on a thread of their own, on the grid:

| | Keys | Gamepad | Wheel (Logitech G29) |
| :-- | :-- | :-- | :-- |
| Throttle, brake | W, S (F and G half way) | Right stick up, down | Pedals |
| Steer | A, D | Left stick | Rim |
| Handbrake, on a car that has one | Tab, held | | |
| Gear up, down | E, Q (N neutral) | ✕ (Xbox A), □ (X); both together neutral | Right, left paddle; both together neutral |
| Pause menu | Esc | Options (Menu, Start) | Options |
| Replay, and back | T | ○ (B) goes back; pause menu to open | Pause menu |
| Grid start | Backspace | Share (View, Back) | Share |
| In-car menu: next tab, close | Enter or I, O | ○ (B): tapped, held | ○: tapped, held |
| In it: choose, change | Arrows (or - = and , .) | D-pad | D-pad |
| The car's extra switches A, B | 1, 2 | | |

These are the ones it starts with. Settings › Controls gives each action other keys (two each) and buttons: choose a
place, then press the key or button; one that did something else is swapped with it or taken from it, and the line under
the table says so. Keys can drive on the arrows instead of W, A, S and D; a gamepad has six layouts, its pedals go on the
triggers, on a stick or anywhere else, one by one, with a clutch if wanted; and the wheel's page takes the buttons of whatever
else is plugged in (a button box, a shifter). A wheel other than the G29, pedals with a plug of their own, a clutch or a
handbrake's lever are calibrated there: "Calibrate all", or one part at a time, asks to leave it at rest, then to turn or
press it, and shows live what the car gets. The keys are
kept by their place on the keyboard and shown as it prints them. Esc, F11 and / stay as they are. `content/bindings` has the
rules, the web version's (`lib/input/bindings.ts`), and `app/control_bindings` what the screens ask of them. With no pedal
on the right stick (and the left one steering) it turns the driver's head in the views from inside the car.
Settings › Controls › Controller can swap the sticks: the right one steers, and the throttle and brake go to the left.
The keys work with either, as in the web version: their pedals ramp and ease off past the tyres' grip when the car's ABS
or traction control is off (not on the Sim level, which has no such help), and keys and stick steer through the web
version's steering assist, with its stick curve and dead zones. What drives is chosen under Settings › Controls › Device: Automatic takes the wheel when there is one, else
the gamepad; Controller drives with the gamepad while a wheel is plugged in too, which then feels no force; Keyboard leaves
both alone. (In the web version that choice doesn't take the car from a wheel.) Of a gamepad that doesn't drive only the
buttons that aren't the car's count (pause, view, HUD). Its rim turns the car's steering
wheel 1:1, up to the car's own lock (900 degrees on the Scirocco and the Bonneville), at the rotation its driver is set
to: on Linux read from the driver's `range` file, so a change in Oversteer or the like counts, else 900. The brake has
the web version's curve, and the clutch pedal counts once it is pressed past half way, the car working its own until
then. With "Force feedback: on" (or `--ffb`) the wheel pulls as the web version's does for a belt or gear base, with
its settings for one: the steering's pull, worked out after every 2 ms step of the car, through its curve, minimum force
and damper, with the soft lock at the car's lock, the guard against a wall's knock, and the kerb, ABS, slide, rough
ground and gear change felt as buzzes on top. It pulls only while you drive with the wheel, never for the autopilot, and
lets go when the game is paused, when the car stops getting frames, and on exit. The car
sounds as the web version's does in Chrome, through a port of Chromium's Web Audio nodes: its engine loops follow the
revs and the throttle, with the gear changes, lifts, tyres' squeal and scrub, the ground under them, and the wind. A
mod car plays its own sound bank, from the folder its `mod.json` names: its engine loops, turbo and gearbox whine
(or each pair of gears by itself), the gear changes, limiter, blow-off, pops and backfires, its own skid, traction control, wind, tyres and bodywork (a
converted Assetto Corsa car's, too). A file of the bank that is missing stays silent, as in the web version, and is
named on the terminal; one of its engine loops missing, or a bank that can't be read, and the car plays the web
version's own engine loops, built into the program, as the Scirocco does. The cockpit, hood and bumper views sound as
from inside, and pausing stops it. The nearest eight of the other cars are heard where they are round the head (best with
headphones), by the outside of their own banks: their engines with the pitch of their speed as they pass, their skids and
touches (`audio/other_cars_sound`). One without a bank is heard by the built-in loops, where the web version leaves it
silent. The menus can sound too, as the web version's do: a soft sound for each move, choice,
step back, switch or step of a slider, never while driving, in one of three recorded sets (a felt piano, a desk,
a marimba: `audio/ui/`, with where they come from). They are off until Settings › Audio › Interface sound turns them on.
The web version's fourth set, made in the browser for when its files don't load, is left out. Settings › Display ›
Graphics can cap the frames drawn at 30, 60, 90 or 120 a second (none by default: as many as the screen shows); the
keys, pedals and wheel are still read about as often as without. While the car is driven, the web version's own HUD, its default layout (Blade), shows
the speed, the gear on its tile with the rev lights closing in on it (cyan at the shift point), the revs, and the delta
to the best lap with its bar, at the bottom, between the tyres (their set, what is left of it, each one's temperature or
puncture), the fuel with the laps it lasts, and the traction control, ABS, brake bias and engine map as they are set; top
right the lap's time and the last, best, optimal (best sectors) and predicted lap, with the lap's three sectors under
them; top left the session and the lap, and the circuit's map with the car on it: the whole lap, or zoomed
round the car with the road ahead pointing up (Settings › HUD › Instruments, in Advanced); bottom left the last six seconds of
throttle, brake and steering with the pedals' bars, or, with a wheel that pushes back, its force meter, which says when the
force clips and suggests a better strength for this car (a click takes it; Settings › Controls › Force feedback clears it).
In a race the gaps to the cars before and behind stand under the map, and names with places over the cars; a radar comes up
while a car is close beside or behind.
After each lap in practice a line sums it up, and a click on it shows the sectors, the speeds and each corner; Settings also
has a panel with how the suspension, the tyres' grip and the air work. Settings › HUD sizes it all from 75 to 150 % and has rows for those, the delta bar, the inputs beside a wheel's meter and
a frame rate counter (Instruments), and for the race's messages. Under Layout the layout is chosen too, by its picture: Blade, as told here, Trackside (nearly no
panels: readouts in the corners, the cars near on the road, a rev dial), Racing line
(the cars near, a delta bar, one cluster, four pages), Endurance (the whole order, a round rev counter, the car's state), Pit wall
(tables, nothing else), Minimal (speed, gear, delta, lap), or one after a kind of game: GT-Like (a lap timer at the top, round
or digital instruments, arcs for a car in the blind spot, the start as a ring), F1-Like (the order, sectors, two dials) and
ACC-Like (timing, the cars near, race control's line, a radar, tyres by strips; ' changes its list to the order). The first
and last of these have a switch for each part, shown under Instruments. Then there are layouts after other projects' HUDs, with
their authors, licences and sources: TinyPedal (many small tables, each with its switch), irDashies, RaceVision, Head to Head
(the car before and the one behind), Retro UI (a round dial), Blocks and Grand Prix. In a drive's
pause, Edit layout there moves, resizes and hides the groups of the one chosen, with the mouse, the keys or a pad, and
Settings opens on Quick settings, with what is changed most often. Settings › Audio has a beep at the shift point, and a spotter (off at
first): a voice that calls the cars alongside and a blue flag, one of three, as on a team's radio (`audio/spotter`; its clips
are in `public/audio/spotter`, Apache 2.0). There is music too, but none comes with the program, as the web version's is for its own site: put your own MP3, FLAC, Ogg
Vorbis or WAV files in the folders `menu`, `race` and `results` of `~/.local/share/librecorsa-desktop/music`
(`%APPDATA%\librecorsa-desktop\music` on Windows; Settings › Audio › Music opens it), or the soundtrack's pieces by their
ids beside those folders (`air.mp3`; the list is in `audio/music_catalog.cpp`), which then also play in the show before a
career's round. It plays in the menus, over results and replays and, once turned on, while driving, where K brings the next
piece. The HUD's numbers are worked out as the web version's are, the delta from the best lap's trace every 10 m, in the
same faces (Geist Mono and Chakra Petch, from `src/app/fonts`, SIL Open Font Licence). At the top centre it warns of
driving the wrong way round the lap, after two seconds of it, in a slimmer line if Settings › HUD › Race messages says so. (A warning of low fuel is there too, but as in the web version
only races burn fuel, so it waits for them.) "Let the autopilot drive" (or P) gives the car to the autopilot, and any key, pedal or push of the stick takes it
back. Esc pauses: the car stands, the wheel goes limp, and the pause menu offers Resume, Grid start, Settings and Main menu, back to the title screen once you confirm it (↑ ↓ or
the D-pad to move, Enter or ✕ to choose, Esc or ○ to go on). Grid start, or Backspace while driving, puts the car back
on the grid for a new run, as the web version's does in practice: standing, the autopilot off, the lap times and best
lap kept. The web version's Backspace gives a flying lap; that needs its AI's planner, so it waits for milestone 8. H
hides the HUD for the run, R shows or hides the racing line on the road, C changes the view (behind the car, cockpit, hood, bumper, around the car; Y or △ on a gamepad), and held it opens the panel that moves the seat in the cockpit and dash views, kept for each car (`app/qml/SeatPanel.qml`; the car waits). While driving, Alt with the arrows, − and = or [ and ] moves the seat too, Alt+0 puts it back, and [ and ] alone narrow and widen the view. Ctrl+Q quits. F11 or Alt+Enter switch between a window and fullscreen
(on the screen the window is on) anywhere, in the menus and while driving, as does Settings › Display › Interface and
the desktop's own fullscreen control; the program starts as it was left (`desktop.windowMode` in the settings file, a
key the web version never reads), and `--fullscreen` or `--windowed` start it so for one run without keeping it. The view (chase, cockpit, hood or bumper), force feedback and the
speed's unit ("Speed: km/h" in the panel, or mph) are kept in `settings.json` in the system's config folder, with the
rest of the web version's settings that the port has (the aid preset, gearbox and clutch, the steering assist, the
keys', pad's and wheel's tuning, the wheel's force, the volume, the menus' sounds): a file from the web version drives the same
(`~/.config/librecorsa-desktop/` on Linux; `--settings FILE` for another, `--settings ""` for none), in the web
version's own layout and read by its rules; anything else in the file is left alone, and one that can't be read is
moved aside to `settings.json.unreadable`. `--ffb` turns force feedback on for one run without keeping it; pictures and
the self-test keep no settings. Beside it, `garage.json` keeps the garage's setups, one per car model (a mod's is its
base car's), each under the web version's own storage key and in its layout; the car starts with its model's, in the
ranges of its setup sheet; it also keeps the setups saved by name and the player's own TC and ABS levels per assist
preset. The Garage (`app/qml/garage/`, the web's EngineersGarage over `app/garage_model`) changes them: in the title
screen's Garage panel and as the pause menu's Garage, it shows the car, the saved setups (a name and Save, Reset all,
each one to load or delete, the last action's note with Undo) and the setup sheet page by page (Tyres, Electronics,
Mechanical, Dampers, Aero, Fuel: a dot on a page with changes, Reset page, a dot and a reset on each changed row, the
hint for the way a row moved, both ways with the cursor on it); each change goes on the car at once, while driving
too, and is kept. A setup is shared as the web version shares it (`content/setup_share`, the web's `setup-share.ts`):
Share code puts an `LC1-` code of the setup as it stands, or of a saved one, on the clipboard; Import takes a code or
the JSON pasted, or a `.json` file from the list of those in the Downloads, Documents and Desktop folders (where a
browser would open a file picker), says what it holds and puts it on the car, saved too with Save & apply; the
download button writes `setup-<car>-<name>.json` to the Downloads folder. Codes from the web version work here and the
other way round. While a car is out, the Tyres page ends with the web's Tyres and brakes now card (`hud/tyre_card`, the
web's `TyreBrakeGrid`): each corner's tread heat across its strips, the tread left, the pressure against the best, the
brake disc's heat and the pads' grip, the tyres' conditions, in °C or °F and bar or psi as the settings say. Its words
are the web's `menu.garage` texts; after a change there, from the repository's root:

The folder `laps` beside them keeps the best practice lap of each circuit, car and class (aids, realism, dry or wet) and
the last one, as `.json` files that the web version reads too.

```sh
npx tsx native/tools/export-garage-texts.ts
```

The share code's knowledge of the web version's cars (each model's name, sheet and first compound) is in
`content/setup-share-cars.json`; after a change to the cars, `npx tsx native/tools/export-share-sheets.ts`. The share
code and the card are checked against the web's own code, the card rendered with React
(`tools/share-reference.ts` and `tools/tyre-card-reference.ts`; their outputs are `tests/share_reference.json` and
`tests/tyre_card_reference.json`).

The liveries (`content/car_livery`) are checked against the web's own functions over made-up packages and models;
`npx tsx native/tools/livery-reference.ts > native/tests/car_livery_reference.json` makes the answers again.

KTX2 pictures (`content/ktx2`: a model's `KHR_texture_basisu` textures, and liveries) are transcoded as the web's loader
does for a desktop: ETC1S to BC1, or BC3 with alpha, UASTC to BC7, and plain pixels where a size doesn't fit blocks of
4. They stay packed on the graphics card, with the file's own smaller copies. Checked byte for byte against that loader
run in Node over the pictures in `tests/ktx2/`: `npx tsx native/tools/ktx2-reference.ts >
native/tests/ktx2_reference.json` (the tool's own notes say how to make the pictures, or many more, again).

The car's lamps (`content/car_lamps`, `content/car_signals`) and instruments (`content/car_dash`, `content/dash_page`:
needles, shift lights, digital dashes, odometers, the wheel's screen) are checked against the web's own code over made-up
cars. That code is upstream's newer one until step 6.8, so `tools/lamps-reference.ts` and
`tools/instruments-reference.ts` run inside a checkout of upstream's `main`; their own notes say how, and how to compare
cars of one's own.

The in-car menu (`app/mfd_model`, `app/qml/Mfd.qml`, rules in `input/mfd`) is a line at the bottom right until a press
opens it. Car has the dials that the car has (brake bias, traction control, ABS, engine map, differential, and four
presets of them, which can have keys of their own); a dial turned works at once, at any speed. Pit, where the circuit
has a pit lane, calls the car in and says what the crew is to do: the next tyres, or one of three plans. Info has a list of the
laps driven and the tyres' temperatures, pressures and wear. The mouse works it too; Shift and a click on a preset's
name keep the car's dials as that preset. Settings › HUD › Instruments can have it close by itself (MFD auto-fold). The
extra switches open what a car's mod has on them, such as its bonnet or boot, only while the car stands, and they shut as
it drives off.

Once called in, the way to the box is painted on the road (Settings, Driving, Assists), with the box and its sign, red
while the crew works and green to go. The limiter (`\`) holds the lane's limit, by itself where the limit is. A stop, and
a car that can't go on, are told of at the top centre. Such a car can be towed to its box: hold Home, or Restart on a
gamepad. `--player --pits 150` starts 150 m before the box, to try it.

With Practice damage on (Settings, Driving, On track; off at first), barriers break the car: its downforce, suspension
and tyres. What is broken shows under the map, and the crew repairs it in the box. A wreck begins a new flying lap,
repaired. `--player --crash front,14` starts with the car broken by a hit at 14 m/s, to look at it.

The Settings screen (`app/qml/settings/SettingsScreen.qml`, from the title screen or
the pause menu) is the web's: categories on the left, tabs and cards of rows, Simple or Advanced (Y), a reset on each
changed row (Delete or X) and card; each change is saved and takes effect at once, while driving too. Its rows are the
web's own definitions; after a change to them, from the repository's root:

```sh
npx tsx native/tools/export-settings-rows.ts
```

The cars and circuits come from mod packages (a folder with a `mod.json`, as the web version's `npm run mod` makes
them): the built-in content's (`test-content` in the repository: the test Bonneville three folders down, and the Test
Pad) and those in folders of one's own mods. `content/game_content` finds, reads and checks them as the web's loader
does (its `mod.json` rules, the package's id, its cars' physics files) and lists their cars and circuits as the web's
registries do; a folder with an `_index.json` (the web's `public/mods/`) has the packages it lists, any other the
packages found in it. Cars on a vehicle model the port hasn't yet (all but the Scirocco's, the Skylines', R33 and R32, the AMG GT3's, the LC-GT3's, the LC-LMDH's and the LC25's) are listed but can't be
driven. `content/content_browser` is the web's car and circuit browsers without the drawing: the search (accents
folded), filters with their counts, sorts and their headings, favourites and recents (`library` in the settings; the
port keeps a mod's ids, which the web's reader drops). After a change to the web's loader or browsers, from the
repository's root, and check that the content test still passes:

```sh
npx tsx native/tools/mod-manifest-reference.ts > native/tests/mod_manifest_reference.json
npx tsx native/tools/content-browser-reference.ts > native/tests/content_browser_reference.json
```

A circuit whose track data names a model of its own (`metadata.mesh.url`, a .glb in its package, as the web version's
converted circuits do) is drawn from it, with WebP or KTX2 textures; others, or one whose model can't be read, are drawn from
their samples as before. `content/circuit_model` makes the model ready as the web's scene builder does: colliders
and surfaces hidden, the circuit's cut materials and scenery boxes left out, the scan's materials cleaned (a
see-through material that is really opaque or cut out made so, its picture read at 128 × 128 as Chromium reads it),
paint pulled over the ground. Its wetness comes with step 7.13. The checks: the web's own code, cut out of `scene-builder.ts` and run in Node on made-up models, and its picture reading run in Chromium (both
needed only after a change to them):

```sh
npx tsx native/tools/circuit-model-reference.ts > native/tests/circuit_model_reference.json
npx tsx native/tools/alpha-kind-reference.ts > native/tests/alpha_kind_reference.json
```

`--player` and `--autopilot` start with either, and `--timings` then also shows how well the simulation keeps
time. An hour of it, as a test (`LCD_DRIVE_PACE=5` makes that five times as fast):

```
LCD_DRIVE_SECONDS=3600 build/gcc/tests/lcd_content_tests -tc="a long drive*"
```

"Play the recorded lap" shows the web version's car driving the Test Pad, from a trace that
[tools/trace-recorder](tools/trace-recorder/README.md) makes (`--recording FILE` for another one); C changes the view:
cockpit, dash, T-cam, hood, bumper, chase close, chase, chase far, around the car; the shoulder, low chase and helicopter views are in Settings. `--drive chase,30` keeps it still 30 seconds in, for pictures. The panel has live bars for each controller plugged in:
wheels (the Logitech G29, and others once calibrated), gamepads, where the left stick steers and the right one is the throttle (up) and the
brake (down), and the plain axes of anything else. "Play tone" plays a quiet test tone and counts gaps in the sound;
`--tone` starts with it on. "Test force feedback" makes a wheel pull gently right, then left, after three seconds; any
key or click stops it. `--timings` prints the frame rate and how long the graphics card takes for a frame, every second.

F9 shows the computer's use while driving (`--usage`: from the start), renewed every second: the whole computer's CPU,
the game's share of it and the busiest core; the graphics card's use by every program, the game's share, its time for a
frame, and the card's memory. The game's own figures are measured everywhere; the whole CPU's
come from Linux's `/proc/stat` or from Windows, and the whole card's and its memory from what its Linux driver tells in `/sys`, which
amdgpu does. What isn't known is left out. A card that has little to do slows its clock, so a high share at a low load
is no sign of trouble: the time for a frame says more.

The headlights come on by themselves in the dark. U switches them on or off while driving, Y flashes the high beam as long
as it is held; on a gamepad pressing the left stick flashes, and switches when held for half a second. `content/headlamps`
finds a car's lamps, `shaders/headlamp.glsl` has the beam's shape. The check:

```sh
npx tsx native/tools/headlamps-reference.ts > native/tests/headlamps_reference.json
```

The other cars' headlamps light the circuit, but not the cars: `render/road_beams` picks the nearest (2, 4 or 8 by preset),
checked against:

```sh
npx tsx native/tools/road-beams-reference.ts > native/tests/road_beams_reference.json
```

`--full-garage` offers in the Garage what the web version left out in December 2026 as well: springs, dampers, brakes,
differential, ride height and more on the Scirocco and the cars made on it, and a few rows on the Skylines
(`content/full-garage.json`, taken from the web's sheets before that change). Without the option a car leaves the
garage without what was set there, and the next change to its setup drops it; setups saved by name keep it.

Settings › Display › Graphics has Quality (Low, Medium, High), the resolution the scene is drawn at, Sharpen and Sharp
Low. `--graphics high,70,sharpen` (a quality, then if wanted a resolution from 50 to 150 percent and `sharpen`) draws so
for one run whatever the settings say, as pictures with `--view` and `--drive`, which don't read them, need.
`--shadows none`, `even` or `soft` does the same for the sun's shadows alone: none, with edges of one width, or with
edges softer the farther what throws them. `--timings` shows what each costs; the card slows its clock when it has
little to do, so compare times only at the same clock. What each quality asks for is checked against the web's code:

```sh
npx tsx native/tools/graphics-plan-reference.ts > native/tests/graphics_plan_reference.json
```

From nearby the ground shows scans of real asphalt, kerbs, gravel, grass and concrete (`public/surface/`, CC0, built into
the program), and cars leave rubber, skid marks, dirt and marbles on the road, all but on Low. `render/road_marks` says
what a car leaves, `render/road_surface` keeps it in a picture on the card. What it leaves is checked against the web's
`TrackStateMap`:

```sh
npx tsx native/tools/road-marks-reference.ts > native/tests/road_marks_reference.json
```

Over the finished scene come the darkening of creases (`render/occlusion`; Medium and High), the glow round bright things
(`render/bloom`; High) and, facing a low sun, a darker picture that glows less (`render/sun_glare`); `shaders/tone_map.frag`
puts them together. Settings › Display › Camera has effects that grow with the car's speed, all off at first: a wider view,
darker corners and a blur away from the middle (`sim/camera_feel`). How much of each is checked against the web's code:

```sh
npx tsx native/tools/after-effects-reference.ts > native/tests/after_effects_reference.json
```

A car's materials are corrected as the web corrects them once the model is read (`content/car_finish`): paint gets metal
flake and a slightly uneven lacquer, cloth its nap, a cabin too dark for our light is lifted. All of it but the correction is
off on Low. Off the road a car gets dirty (`sim/car_grime`); a new run starts clean. Checked against the web's code, with
`MODELS=a.glb:b.glb` for cars of one's own (then `LCD_FINISH_REFERENCE=` that file for `lcd_content_tests`):

```sh
npx tsx native/tools/car-finish-reference.ts > native/tests/car_finish_reference.json
```

On Medium and High the car reflects the circuit around it (`render/car_reflections`), drawn a side at a time so that no frame
has much to do. `render/reflection_pace` says when each is due, checked against the web's code:

```sh
npx tsx native/tools/reflection-pace-reference.ts > native/tests/reflection_pace_reference.json
```

The cars besides the player's are drawn together, each part once for all that show it (`render/car_field`), plainer from
farther away (`content/car_levels`); `content/other_car` moves them and `sim/visible_cars` says which are drawn.
`--field 20` puts twenty on the circuit, `--field 20,ID,ID` of listed models. Their rules are checked against the web's code:

```sh
npx tsx native/tools/car-levels-reference.ts > native/tests/car_levels_reference.json
npx tsx native/tools/visible-cars-reference.ts > native/tests/visible_cars_reference.json
npx tsx native/tools/other-car-reference.ts > native/tests/other_car_reference.json
```

What cars do to each other, the air behind them (`sim/car_wake`) and contact (`sim/car_contact`), is in
`sim/cars_together`, checked by drives of several cars in the web's code:

```sh
npx tsx native/tools/cars-together-reference.ts > native/tests/cars_together_reference.json
```

In a drive the computer drives them (`sim/traffic`), on the simulation's thread. `sim/computer_drivers` is one driver and a
field of them; `sim/driver_tuning` sets a car's pace for its driver, `sim/driver_hands` works its controls, `sim/section_learning`
learns each corner from the laps before, and `sim/dice` is the web's chance. `sim/traffic_plan` plans each one's way among the
others and the player (follow, pass, cover, give room, go round what stands there), by the rules in `sim/racecraft`.

`sim/race` makes a race of them ("Race AI" on the title screen): the grid, the lights, everybody's laps, and who is where
(`sim/race_order`, `sim/race_timing`). `sim/race_start` has its lights, its rolling start and what moving too soon costs; the
lamps at the circuit are `render/start_lamps_look`. `sim/race_incidents` judges the cars that touch, and `sim/track_limits` the
player's driving, for which `sim/player_limits` watches the car, in a race and alone. What the HUD and the result say of the race
is in `hud/race_tables`, `hud/race_feed` and `hud/race_control`, and `app/race_model` gives it to the screens in `app/qml/race`.
Both judges are compared with the web's:

```sh
npx tsx native/tools/track-limits-reference.ts > native/tests/track_limits_reference.json
```

`sim/flags` has the yellow and blue flags, the virtual safety car, and what the player may not do under them. What the
marshals' posts show is in `sim/post_flags`; `content/flag_posts` finds the posts and `render/flag_panels_look` draws their
panels. `--flags yellow` (or `green`, `double`, `blue`) lights the next one, to look at it.

`--replay 20` with `--player` or `--autopilot` plays the drive back after 20 seconds, `--replay 20,-2` backwards at twice the speed. The last 20
minutes of every car are kept for it (`sim/replay`), some 35 MB with 20 others.

In the replay Space plays and stops, ← and → go 5 seconds back or on, comma and period one frame, Tab and Shift+Tab to the
next car or the one before, C to the next view. Esc pauses over it and Resume comes back to it; T or Exit goes back to the
drive, in the view it had. On a pad the D-pad moves along the bar and ✕ (A) presses. `app/replay_model` is what the bar
(`qml/ReplayBar.qml`) and the followed car's panel (`qml/ReplayHud.qml`) show, `sim/replay_view` what is said of that car. The
followed car is heard as the player's own, by its own sounds, and the player's car then among the others.

The bar marks what is worth another look: contacts, walls, overtakes, trips off the road, slides and the fastest lap, the 30 best at
most (`sim/replay_highlights`). Highlights plays them one after another, N goes on to the next and Stop leaves them.

Flashback (F) drives on from the moment shown, in practice and in a race that is on: every car, the race's clock and what was
broken go back to it (`DriveThread::flashback`), and the lap no longer counts.

Export clip saves what was shown up to the paused moment as a video, from the camera chosen, in the player's folder for videos
(`app/clip_model`, `app/clip_writer`). The replay goes on by a sixtieth of a second for each picture, so the video is even however
long they take. Qt 6.12 misleads the encoder about the time, which makes files many times too large: the first clip is
preceded by a short trial that finds this out (`clip::RateTrial`).

`--ghost FILE` lets the ghost drive a lap saved here or by the web version, for the circuit shown.

"Lap telemetry", on the title screen, in the pause menu and on a lap's card, lays two of those laps over each other.

Racing against other people is in `net/` (what is said between the players, the checks on what comes in, the way into a room) and
`online/` (the network, by libdatachannel, which the build fetches from GitHub at a fixed version; `-DLCD_ONLINE=OFF` builds without
it). Multiplayer, on the title screen and in the pause menu, opens a private room or joins one by its code, on the web version's own
room server; Settings › Driver takes the address of another. Players of the web version itself can't be met: their cars drive by
other physics. The web's own code is the reference (`tools/car-packet-reference.ts`,
`room-messages-reference.ts`; with `WIDE=1` many more, read by `lcd_net_tests` with `LCD_CAR_PACKET_REFERENCE=FILE` and
`LCD_ROOM_MESSAGES_REFERENCE=FILE`). `lcd_online_tests` meets over the real network of this computer; with
`LCD_ROOM_SERVER=ws://127.0.0.1:8787/api` at the web's own server, run here by `wrangler dev` in `cloudflare/`.

The career's rules are in `career/`, checked against the web's careers played step by step (`tools/career-reference.ts`; with
`WIDE=1` many more, read by `lcd_career_tests` with `LCD_CAREER_REFERENCE=FILE`). Career on the title screen shows them; the
save is `career.json` beside `settings.json`. The career's own cars and circuits aren't here, so its rounds can only be driven with others:
`--career-stand-ins FILE` puts those in their places (`{"cars": {"liana": "mod:..."}, "circuits": {"rwanda_official":
"test_pad"}}`). `--career-state native/tests/career_states.json,hub` shows the screens in one of the states written by
`tools/career-states.ts`, for pictures. Before a round comes its show (a row under Race presentation in Settings switches it off): the space bar or
any button goes on, two presses soon after each other pass over it, Enter starts.

What the player has driven is kept beside `settings.json`: best laps in `laps/`, the last 50 races in `races.json` and the
totals shown in Settings › Driver in `driver.json` (`content/driver_record`), each in the web version's own form.

`--field-apart 12` starts them in a bunch before the player's car instead of all round the lap.
Whole races of theirs are compared with the web's (about a minute):

```sh
npx tsx native/tools/computer-drivers-reference.ts > native/tests/computer_drivers_reference.json
```

A car's wheels turn about their tyres' own axles and blur at speed (`content/car_wheels`); a driven car's tyres are drawn flat on
the road and pulled about by their grip (`content/tyre_seating`, `render/shaders/tyre_shape.glsl`), worn and dirty
(`content/tyre_look`). A car whose model has no driver gets a stand-in (`content/stand_in_driver`), a model that the first of
these makes from the web's code; the rest check all this against it:

```sh
npx tsx native/tools/stand-in-driver.ts > native/content/cars/stand-in-driver.glb
npx tsx native/tools/stand-in-driver-reference.ts > native/tests/stand_in_driver_reference.json
npx tsx native/tools/car-wheels-reference.ts > native/tests/car_wheels_reference.json
npx tsx native/tools/tyre-seating-reference.ts > native/tests/tyre_seating_reference.json
```

Where each driving view's camera is, and what shakes it, is in `sim/driving_camera`; its places on a car in `content/car_rig`,
the player's own seat in `sim/driver_seat`, the driver's neck and the helmet camera in `sim/driver_head`:

```sh
npx tsx native/tools/driving-camera-reference.ts > native/tests/driving_camera_reference.json
```

F8 films the car from beside the track and F7 flies a camera anywhere (drag to look, W A S D, Q and E for the height, the
mouse wheel for its speed, R back to the car; a gamepad's sticks and triggers too); the car gets no steering and no pedals
meanwhile. The same key goes back. The places beside the track are in `sim/trackside_cameras`, moved to where the circuit's
walls and trees (`content/sight_blockers`, `sim/sight_lines`) leave them a view as it loads; the free camera is
`sim/free_camera`:

```sh
npx tsx native/tools/trackside-camera-reference.ts > native/tests/trackside_camera_reference.json
```

`sim/day_clock` is the hour on the circuit: the sun's course, the air's and the road's temperature. `render/daylight` turns
the sun's place into the light, the haze, the sky and the exposure, and `render/colour_look` into the small change of colours
at dusk and at night. `--time 19:30`, or a name such as `dusk`, starts drives and pictures at that hour, whatever the
settings keep. All of it is compared with the web version's own:

```sh
npx tsx native/tools/daylight-reference.ts > native/tests/daylight_reference.json
```

`sim/car_particles` is what a car's tyres throw up and leave beside the road, and `render/particles` draws it. It is compared
with the web version's own, with the same chances:

```sh
npx tsx native/tools/car-particles-reference.ts > native/tests/car_particles_reference.json
```

`content/car_fumes` is what a converted car's exhausts and brakes give off, compared in the same way with
`native/tools/car-fumes-reference.ts`, and `render/fumes` draws its flames and sparks.

`sim/weather` is the weather: clouds, rain, wind, how warm the air and the road are, the water on the road and the line that
cars sweep dry in it. The car feels all of it. `--weather light_rain` (or `clear`, `overcast`, `heavy_rain`, `drying`,
`dynamic`) starts drives and pictures in it. It is compared with the web version's own, and `driven-car-reference.ts` has
drives in each:

```sh
npx tsx native/tools/weather-reference.ts > native/tests/weather_reference.json
```

What rain looks like: `sim/puddles` finds where the road holds water, `render/wet_road` says how wet it is and which lamps it
mirrors, `render/road_marks` keeps where tyres have pushed the water away, and `shaders/wet.glsl` and `wet_lamp.glsl` draw it.
`Material::wet` is what a circuit's surface does in the rain. Each of a model's pipelines is made twice, for dry and for wet,
so that a dry road costs nothing more. The references are the web's own code, run on upstream's:

```sh
npx tsx native/tools/puddles-reference.ts > native/tests/puddles_reference.json
npx tsx native/tools/wet-road-reference.ts > native/tests/wet_road_reference.json
npx tsx native/tools/rain-reference.ts > native/tests/rain_reference.json
npx tsx native/tools/tyre-spray-reference.ts > native/tests/tyre_spray_reference.json
```

`render/rain_look` says how the falling rain is lit and moves, `render/falling_rain` draws its streaks and the headlamps'
beams in it, and `content/cabin` where a closed car keeps it out (`shaders/rain_clip.glsl` cuts the streaks there). `sim/tyre_spray` is the water that
tyres throw up, `render/spray_look` its light and `render/spray` draws it.

Water on the glass: `content/windscreen` finds a car's windscreen and side windows, `sim/windscreen_water` moves the drops
(`sim/glass_drops`) on it or on the driver's visor, `sim/wipers` is the wipers' switch and what their blades cross, and
`content/car_wipers` finds and turns the car's own wipers. `render/glass_water` draws the drops into a map of the glass, how
high the water stands and which way it leans, and then the glass over the finished picture, which the drops bend.
`tools/windscreen-reference.ts` runs the web's:

```sh
npx tsx native/tools/windscreen-reference.ts > native/tests/windscreen_reference.json
```

The racing line on the road (R; its options are in Settings, Driving, Assists) is worked out in `sim/live_guide` (the
speeds to brake from, for the grip and weight the car has) and `render/racing_line_look` (its marks and the lines along
the road's edges), and `render/racing_line` draws it. All are compared with the web version's own:

```sh
npx tsx native/tools/racing-line-reference.ts > native/tests/racing_line_reference.json
```

The people in the stands and the marshals are placed by `content/crowd` when a circuit loads: on the materials named as
seats or stands, and at its marshal posts. `render/crowd_look` picks those near the camera (none on Low), and
`render/crowd_view` draws them. `--crowd-flashes` has their cameras flash at night. The posts themselves are found by
`content/marshal_stations`, for the flags' panels too. All but the drawing is compared with the web version's own; a circuit's own model can be compared too (see the tool's first lines):

```sh
npx tsx native/tools/crowd-reference.ts > native/tests/crowd_reference.json
```

On Medium and High the sky is the physical one: what sunlight makes of the air, after Eric Bruneton's model. The web works
its tables out on the graphics card at each start; here the web's own generator made them once, and the part a circuit needs
(up to 9,020 m) is `render/atmosphere.bin`. `render/air_look` says what the hour and the weather make of it, `render/sky` draws
it, and `render/air_haze` the haze between the eye and far things (High only; it needs the card's `dualSrcBlend`). Low keeps the
plain sky. This makes both the tables (in the folder it runs in, `native/render/atmosphere.bin`) and what the tests compare
with; it needs Chromium and a graphics card:

```sh
npx tsx native/tools/atmosphere-reference.ts > native/tests/atmosphere_reference.json
```

The tables and lookups keep their authors' licences: `render/LICENSE.atmosphere` (BSD-3-Clause and MIT), installed with the rest.

The clouds in that sky are `render/cloud_recipe` (which ones there are), `render/cloud_field` with `shaders/clouds.glsl` (what
they are made of and how light goes through them) and `render/cloud_view` (the passes that draw them). `--cloud-seed N` gives the
same clouds each time. The first tool makes what the recipes are compared with; the second the noise they are
made of too (in the folder it runs in, `native/render/clouds.bin`), and it needs Chromium. Their licences are in
`render/LICENSE.clouds`, installed with the rest:

```sh
npx tsx native/tools/clouds-reference.ts > native/tests/clouds_reference.json
npx tsx native/tools/cloud-march-reference.ts > native/tests/cloud_march_reference.json
```

A converted car's mirrors (its `MIRROR` parts) show the road behind: `content/car_mirrors` aims them and finds what one picture
must show, `render/mirror_glass` draws it. The strip at the top of the screen is `hud/hud_mirror` and `render/mirror_strip`:

```sh
npx tsx native/tools/mirrors-reference.ts > native/tests/mirrors_reference.json
```

`--validate` checks our use of Vulkan while it runs, and `--self-test` does so while it uses the panel and resizes, closes
and reopens the window, then says PASS or FAIL. Both need the Khronos validation layer. After a change to `render/` or `app/`, run the
self-test on each window system there is:

```sh
QT_QPA_PLATFORM=wayland build/gcc/app/librecorsa-desktop --self-test
QT_QPA_PLATFORM=xcb build/gcc/app/librecorsa-desktop --self-test
```

Under `asan` it ends with a report of some hundred leaked bytes, allocated by OpenSSL, Qt and libraries that were
unloaded before the check. Look for `lcd::` in it: that would be ours. With Qt 6.12.1 tens of megabytes more: the pool
of QML's bindings (`QQmlPropertyCapture`), left behind at the end; while the program runs its memory stays level. Under `tsan` it takes longer than its two minutes
(`LCD_SELF_TEST_SECONDS=540`) and may not reach its end: the sanitizer's own runtime stops at some new thread
(`sanitizer_thread_registry.cpp`), Clang's at once and GCC's later. With
`TSAN_OPTIONS=ignore_noninstrumented_modules=1` it leaves out what Qt and the driver do among themselves.

When its output goes to a pipe or a file, Qt writes its own messages, QML's errors among them, to the system journal
(`journalctl --user`); `QT_FORCE_STDERR_LOGGING=1` keeps them in the output.

The interface is built from the parts in `app/qml/ui` (the web version's design system, `docs/DESIGN.md`): `Theme` has
its colours, palettes, radii, shadows and type roles, and `Sheet`, `Card`, `Button` and the rest follow the web's
`src/components/ui`. A sheet is frosted glass: the renderer blurs the scene behind it (`render/glass.hpp`), and the
interface is laid over the scene in sRGB values, as a browser lays a page over its canvas. `--kit all` shows every part,
as the web's `/kit` page does, and `--kit buttons` (or `type-roles`, `setting-rows`, `choices`, `tabs-and-lists`,
`text-fields`, `surfaces`, `badges`, `prompts`, `a-settings-screen`) one group alone at the top, to compare pictures
with that page's; `--kit over-scene` shows a sheet over the live scene. The icons are the web's icon registry
(`src/components/ui/icons/registry.ts`: lucide's and the project's own symbols), named by concept as there (`reset`,
`expand`), as the web draws them; after a change to the registry, from the repository's root:

```sh
npx tsx native/tools/export-icons.ts
```

The menus have one focus for the mouse, the keys and a gamepad (`app/focus_nav`, after the web's `useFocusNav`, and
`docs/DESIGN.md` §7). A screen puts a `FocusNav` on its root; arrows, the D-pad and the left stick move the focus to
the nearest part that way, Enter or A presses it, Esc or B goes back one level, Q / E or LB / RB switch tabs, Menu is
the screen's main action, and the pointer focuses what it moves onto. `--kit a-settings-screen` is a whole settings
screen built this way, with a confirm dialog and toasts. Parts mark themselves with `Nav.zone`,
`Nav.entry`, `Nav.skip` and `Nav.row`, and `Navigation.prompts` says whose glyphs the prompts show: the input used
last. The kit page is driven this way. The search for the nearest part is checked against the web's own over 100,000
made-up screens; after a change there, from the repository's root:

```sh
npx tsx native/tools/menu-nav-reference.ts > native/tests/menu_nav_reference.inc
```

The program opens on the title screen (`app/qml/Title.qml`, the web's `TitleMenu`) over the live scene: the car stands
on the grid, turning slowly (`sim/title_camera`, the web's showroom camera for its title angle), moved by a lens shift
into the part of the window the menu leaves clear. What it says of the circuit and the car comes from their own files
(`app/title_content`). Drive starts the car; the pause menu's Main menu comes back. Settings opens the Settings
screen over it. Circuit, Garage and Credits open their panels beside a slim rail (`app/qml/title/`), as the web's do:
the cursor stays on the entry, Esc or
B goes back to it and then closes the panel, Q / E or LB / RB step to the panel before or after. Circuit is the
circuit browser, and Garage's Change car opens the car browser (`title/ContentBrowser.qml` over `app/browser_model`,
the web's ContentBrowser with CarBrowser's and CircuitBrowser's cards): the search, a list per filter with its counts,
the sort, the wall of cards under their headings and the detail pane with Choose car or Load circuit. Arrows or the
D-pad walk the wall and show the card under the cursor in the pane, right off the wall goes into the pane, Enter or A
on a card goes to its main action, Esc or B from the pane back to its card; F or X stars, / or Y goes to the search; a
double click loads. A car picked and left without Choose car is taken all the same, with a notice, and a browser reopened
within ten minutes is as it was left. Circuits' outlines are worked out on a thread as the browser opens; a car's picture is the
`thumb.webp` beside its model. A car's liveries are picked by their swatches here or in the Garage (also while
driving), and kept for each car. Credits names who made what this version uses. `--dev` opens the old test panel
instead (the self-test goes through the title screen to it). The logo is drawn from the web's own; after a change
there, from the repository's root:

```sh
npx tsx native/tools/export-logo.ts
```

The game's own cars are data files in `content/cars`, built into the program. They are written from the web version, so
don't edit them; after a change there, from the repository's root:

```sh
npx tsx native/tools/export-car.ts vw-scirocco-gtx
npx tsx native/tools/export-car.ts nissan-r33-jgtc
npx tsx native/tools/export-car.ts nissan-r32-jtcc
npx tsx native/tools/car-reference.ts > native/tests/car_reference.json
npx tsx native/tools/vehicle-reference.ts > native/tests/vehicle_reference.json
npx tsx native/tools/driven-car-reference.ts > native/tests/driven_car_reference.json
npx tsx native/tools/controls-reference.ts > native/tests/controls_reference.inc
```

`vehicle_reference.json` has 136 drives for the car's physics, with the hash of every value in every step. After a
change to the web version's physics, record it again, and the [traces](tools/trace-recorder/README.md) too: the tests
skip those that aren't there, with a message. To see which value differs first in a drive, add `--traces "its name"`.
