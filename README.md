<div align="center">

<img src="docs/media/desktop/banner-v2.png" alt="LibreCorsa Desktop" width="100%" />

</div>

A native desktop version of [LibreCorsa](https://github.com/librecorsa/librecorsa), the open-source racing simulator,
written in C++20 with Qt 6, Vulkan and SDL3. It is made on Linux, and there is an experimental version for Windows.

<p align="center">
  <img src="docs/media/desktop/chase.jpg" alt="A Porsche 911 GT3 RS behind the computer's cars at Spa, on the way down to Eau Rouge" width="100%" />
</p>

<table>
  <tr>
    <td width="50%"><img src="docs/media/desktop/cockpit.jpg" alt="A Lotus Exige S's cockpit at Monza, with other cars in the first chicane" /></td>
    <td width="50%"><img src="docs/media/desktop/rain.jpg" alt="The Porsche's cockpit in heavy rain at Monza, its wipers at work" /></td>
  </tr>
  <tr>
    <td align="center"><sub>The first chicane at Monza</sub></td>
    <td align="center"><sub>Monza in heavy rain, with the wipers at work</sub></td>
  </tr>
  <tr>
    <td width="50%"><img src="docs/media/desktop/night.jpg" alt="A Mercedes SLS AMG at night in the rain at Laguna Seca, by its headlights" /></td>
    <td width="50%"><img src="docs/media/desktop/title.jpg" alt="The title screen, with the Porsche at Imola behind it" /></td>
  </tr>
  <tr>
    <td align="center"><sub>A wet night at Laguna Seca</sub></td>
    <td align="center"><sub>The title screen</sub></td>
  </tr>
</table>

<sub>Pictures of the native program, drawn on its own Vulkan renderer. Their cars and circuits are Kunos Simulazioni's,
converted from a copy of Assetto Corsa for personal use. <b>They are not part of this repository or of the download</b>:
see <a href="#cars-and-circuits-in-the-download">what the download has</a>.</sub>

> [!NOTE]
> **This is a fork of LibreCorsa, not the official game.** LibreCorsa's author has agreed to the name and to the
> project, but this port is made separately: report its problems here, not to LibreCorsa. The official game, which
> runs in a browser and has its own desktop app, is at [librecorsa.org](https://librecorsa.org/).

## Download

**[LibreCorsa Desktop 0.3.0](https://github.com/escarneiro/librecorsa-desktop/releases/tag/native-0.3.0)**, a test release:

**Linux** (64-bit, an AppImage)

1. Download `LibreCorsaDesktop-0.3.0-x86_64.AppImage`.
2. Allow it to run: in the file's properties, or with `chmod +x LibreCorsaDesktop-0.3.0-x86_64.AppImage`.
3. Open it. Nothing is installed; to remove it, delete the file.

It needs a system of 2022 or later (Ubuntu 22.04, Debian 12, Fedora 36 or newer). Its settings are kept in
`~/.config/librecorsa-desktop/`; cars and circuits you add are kept in
`~/.local/share/librecorsa-desktop/mods/` ("Mods" on the title screen puts them there).

**Windows** (64-bit, experimental: tried only in Wine so far, not on a real Windows)

1. Download `LibreCorsaDesktop-0.3.0-windows-x86_64.zip` and extract all of it to a folder.
2. Open `librecorsa-desktop.exe` there. It isn't signed, so Windows may warn about it: "More info", then "Run anyway".

To add more cars and circuits, see [below](#adding-cars-and-circuits).

Both need a graphics card and driver with Vulkan 1.3.

It is an early version for testing: [tell us what goes wrong](https://github.com/escarneiro/librecorsa-desktop/issues),
with your graphics card, your system and your wheel or gamepad. If it doesn't start, run it from a terminal and send what
it prints.

### Cars and circuits in the download

| Cars | By | Licence |
| :-- | :-- | :-- |
| LC26 and LC25 Prototypes, single-seaters of 2026 and 2025 | Qvist Designs; shunqi | CC BY 4.0 |
| LC-LMDH, a hybrid hypercar | kilianhoffmann13 | CC BY 4.0 |
| LC-GT3 | LibreCorsa | AGPL-3.0 or later, with additional terms |
| Mercedes-AMG GT3 Evo | Vecarz | CC BY-NC-SA 4.0 |
| 1958 Pontiac Bonneville | everhard, Street Corsa Mods | CC BY-NC-SA 4.0 |

| Circuits | By | Licence |
| :-- | :-- | :-- |
| RISE Motordrome, two layouts | Alp Yalay | Used with permission |
| Nürburgring Nordschleife | LibreCorsa | CC BY-NC-SA 4.0 |
| Madring, Yas Marina | AdityaJainDXB | CC BY-NC-SA 4.0; CC BY-SA 4.0 |
| Mugello | AHZA (Pasquale Grieco) | CC BY 4.0 |
| Town13 Downtown | CARLA Team | CC BY 4.0 |
| Test Pad | LibreCorsa | CC0 |

Credits on the title screen has all of it: who made the sounds, liveries and map data, with links. They are in the download
and not in this repository. No car maker, team, sponsor or circuit has a part in this game.

### Adding cars and circuits

"Mods" on the title screen has three ways in:

- **Import .zip, .7z or .rar** and **Import folder** take LibreCorsa mod packages (an archive, or a folder with a
  `mod.json`).
- **From another game** converts cars and circuits of Assetto Corsa and Speed Dreams, unpacked or in a .zip, .7z or .rar.
  An installed Assetto Corsa is found through Steam.

Archives are told by their contents, whatever their names. These have to be unpacked first: archives with a password or in
several parts, those inside another archive, and a few unusual .rar files (solid RAR 4, or a dictionary over 64 MB). The
game says so when it meets one.

The converter needs [Python](https://www.python.org/downloads/), any version from 3.8, and says so if it finds none. At the
first use it asks to download the rest (the Python version it is written for, Node.js and its packages: about 240 MB,
700 MB unpacked) into the game's own folder; nothing else on the computer changes. A car takes under a minute, a circuit a
few minutes for each layout and up to 6 GB of memory, and a very long one far more (the Nordschleife: about half an hour).

Packages are kept in `%APPDATA%\librecorsa-desktop\mods` on Windows and `~/.local/share/librecorsa-desktop/mods` on Linux;
the same page opens that folder or changes it for another. **Installed** lists the packages, to switch off or remove. A
change counts after **Restart now**.

What you convert from a game you own is for your own use: don't share it. The converter hasn't been tried on a real
Windows: [tell us](https://github.com/escarneiro/librecorsa-desktop/issues) where it
fails. The converters can also be run from the command line: [docs/importing-mods.md](docs/importing-mods.md).

## Where it stands

**In development.** The work happens on the
`feat/native-port` branch, step by step, following the [porting plan](native/PLAN.md).

The web game in `src/` is the reference. Each part is ported from its TypeScript and checked against it: the physics
replays recorded drives of the web version **to the last bit**, and the HUD, controls, force feedback and sound are
compared with what the web version gives for the same inputs.

| Milestone | |
| :-- | :-- |
| 0 to 4: the renderer, the physics, the first drive | Done |
| 5: title screen, settings, browsers, garage | Done, in English only: translations are put off |
| 6: converted circuits and cars | Done |
| 7: graphics | Done, up to the web version's High quality |
| 8: racing | Done: qualifying, races with their starts, stops, damage, penalties and flags, and the podium |
| The rest of the HUD | Done: all sixteen layouts and an editor |
| 9: laps, replay and career | Done, but for many of the career's cars and circuits, which are to be downloaded later |
| 10: full sound | Done |
| 11: online | Private rooms are done; boards, races at set times and accounts are later |
| 12: more hardware | Later |
| 14: physics V4, the web version's newer physics | Being ported, checked against its Rust to the last bit: the ground is done. Until it is whole, the program drives by V3 |
| Cars and circuits | Five cars and six circuits come with the download; downloading the rest in the game is being made |

### What works now

- **Driving**: the web version's 500 Hz vehicle model (V3, which it drove by until late December 2026) in full (tyres, suspension, brakes, aero, gearbox, walls), on a
  thread of its own, with its driving aids and its autopilot. The weather and the road's temperature change the grip.
- **Racing**: "Race AI" on the title screen sets up a race against up to 11 computer drivers, over laps or a time. It has
  standing and rolling starts (by the clutch, if you like), pit stops, damage, track limits, contacts judged, penalties,
  yellow and blue flags and the virtual safety car, with the order and messages on the HUD, and the podium and
  the result at the end.
- **Racing with friends**: "Multiplayer" on the title screen opens a private room, or joins one by its code: practice,
  qualifying and races, with computer drivers if you like, race control and spectators. Everybody needs the same version
  of this program and the same circuit. Players of the web version can't be met, as their cars drive by newer physics. Rooms use
  LibreCorsa's own server, by its owner's leave; the players' computers then talk to each other directly where they can, so
  they learn each other's internet address. Settings › Driver takes the address of another server.
- **Graphics**: a Vulkan 1.3 renderer of its own, with sun shadows, live reflections, working mirrors, tyre smoke and
  marks, any hour of the day and night with headlights, clouds, rain, spray and wipers. Three qualities, the resolution
  and sharpening are in Settings.
- **Views**: chase, cockpit, hood, bumper and others, with a seat and field of view you can set for each car.
- **Controls**: keyboard, gamepads (the DualShock 4 among them) and wheels with force feedback. Every key and button can be
  changed. The Logitech G29 works as it is; other wheels, pedals, clutches and handbrakes are calibrated in Settings.
- **HUD**: the web version's sixteen layouts (Blade, Trackside, Racing line, Endurance, Pit wall,
  Minimal, GT-Like, F1-Like, ACC-Like, and seven under "Third-party": TinyPedal, irDashies, RaceVision,
  Head to Head, Retro UI, Blocks and Grand Prix), chosen by picture in Settings: speed, gear, rev lights, lap times, the delta to the best lap, tyres, fuel, the circuit's map, the race's order and a radar.
  Its groups can be moved, resized and hidden. The in-car menu turns the car's dials and plans the
  pit stop.
- **Laps**: your best laps are kept, to race against as a ghost, to compare in the lap telemetry and to swap as files with
  the web version. The Driver page has your totals and last races.
- **Garage**: the car's setup sheet, setups saved by name, and share codes and files that work with the web version's.
- **Sound**: the car's engine and sound bank, played through a C++ port of Chromium's Web Audio, so it sounds as the
  web version does in Chrome. The menus have soft sounds too, if you turn them on.
- **Replay**: the last 20 minutes of every car, watched from any of them, forwards, backwards and in slow motion: T, the
  pause menu or the race's result.
- **Cameras**: from the cockpit to the helicopter, cameras beside the track (F8) and one you fly yourself (F7), in the
  drive and in its replay.
- **Hybrids and single-seaters**: batteries with the energy rules of 2025 and 2026, DRS, Straight Mode, boost and the
  overtake mode, for you and for the computer drivers.
- **Cars and circuits**: browsers with search, filters and favourites, over those that come with the game and your
  mods, with the cars' liveries, instruments and lamps. Cars converted in the game can be driven. Of those converted on the
  command line, the ones on the base of the Scirocco (`vw-scirocco-gtx`) of the Skylines (`nissan-r33-jgtc`,
  `nissan-r32-jtcc`), of the GT3 cars (`amg-gt3`, `lc-gt3`), of the LC-LMDH (`lc-lmdh`), of the LC25 (`lc25`) or of the LC26 (`lc26`) can; others are listed only.
- **Mods**: a panel on the title screen that imports packages (.zip, .7z, .rar or folder), [converts Assetto Corsa's and Speed Dreams'
  cars and circuits](#adding-cars-and-circuits), switches mods on and off, removes them, and lets you choose their folder.

### Not yet

- Downloading more cars and circuits in the game (the career needs many of them), telemetry for dashboards and motion rigs, online boards and races at set times, triple screens and VR.
- A macOS build, and a Windows one tried on real computers.

Much of this has been checked by automatic tests more than by people driving: some of it, such as wheels other than the
G29, has not been tried on real hardware yet. The [plan](native/PLAN.md) has what is done
and what comes next.

## Building and running

On openSUSE (other systems need the same libraries; [native/README.md](native/README.md) lists them):

```sh
sudo zypper install cmake ninja gcc-c++ qt6-gui-devel qt6-quick-devel qt6-quickcontrols2-devel qt6-multimedia-devel \
    SDL3-devel SDL3_sound-devel vulkan-devel glslang-devel meshoptimizer-devel nlohmann_json-devel stb-devel \
    libvorbis-devel opusfile-devel libicu-devel libwebp-devel libzstd-devel zlib-devel libarchive-devel \
    libopenssl-devel git
cd native
cmake --workflow --preset default        # configure, build and run the tests
build/default/app/librecorsa-desktop
```

It needs a graphics card with Vulkan 1.3. It opens on the title screen: Drive puts you on the grid. `--player` starts
there straight away; `--autopilot` lets the autopilot drive; `--dev` opens the test panel instead of the title screen
(the scene's controls, the devices, the sound and force feedback tests). [native/README.md](native/README.md) has the
other options, the presets and the tests, and how to build the AppImage, the Windows version or a Flatpak.

## Controls

| | Keys | Gamepad | Wheel (Logitech G29) |
| :-- | :-- | :-- | :-- |
| Throttle, brake | W, S (F and G half way) | Right stick up, down | Pedals |
| Steer | A, D | Left stick | Rim |
| Gear up, down | E, Q (N neutral) | ✕ (Xbox A), □ (X) | Right, left paddle |
| Menus: move, choose, back | Arrows, Enter, Esc | D-pad or left stick, ✕ (A), ○ (B) | |
| Browsers: favourite, search | F, / | □ (X), △ (Y) | |
| Drive (title screen) | Enter on Drive | Options (Menu) | |
| Pause menu | Esc | Options (Menu) | Options |
| Replay, and back | T | ○ (B) goes back; pause menu to open | Pause menu |
| Grid start | Backspace | Share (View) | Share |
| Autopilot, view, HUD | P, C, H | △ (Y) for the view, L1 (LB) for the HUD | △ for the view |
| Racing line, headlights (flash), mute | R, U (Y), M | L3 (LS) for the headlights | |
| In-car menu: next tab, close | Enter or I, O | ○ (B): tapped, held | ○: tapped, held |
| In it: choose, change | Arrows | D-pad | D-pad |
| Pit limiter, tow to the pits (held) | \\, Home | | |
| Handbrake, on a car that has one | Tab, held | | |
| LC25, LC26: wing (DRS, Straight Mode) | X | R1 (RB) | □ |
| Boost (held; B keeps it on), overtake mode | Space or Shift, Z | R3 (RS) | ✕ |
| Move the seat (cockpit and dash views) | C, held | △ (Y), held | |
| For testing: CPU and GPU use, odometer | F9, F10 | | |
| Windowed or fullscreen | F11 or Alt+Enter (kept for next time) | | |
| Quit | Ctrl+Q, or Quit on the title screen | | |

These are the ones it starts with: Settings › Controls gives every action another key or button (the arrows can drive
instead), puts the gamepad's pedals on the triggers or either stick, and takes the buttons of a button box, a shifter
or a handbrake lever. With no pedal on the right stick, it looks around from the driver's seat.

## What's in the repository

| Folder | What it is |
| :-- | :-- |
| `native/` | The desktop version: C++ code, its tests, and the tools that record the web version's results to test against |
| `src/`, `scripts/`, `public/` and the rest | LibreCorsa's web game, kept as it is: it is the reference the port follows, and its tools convert Assetto Corsa cars and circuits ([docs/importing-mods.md](docs/importing-mods.md)) |
| `test-content/` | The only car and circuit in the repository: a 1958 Pontiac Bonneville (CC BY-NC-SA 4.0) and the Test Pad (CC0) |

LibreCorsa's own cars and circuits are hosted on librecorsa.org and are not part of this repository; those that come with
the download are packed into it with their authors' leave. Cars and circuits converted with the web's tools go into `public/mods/`, which the native program
doesn't read: give the folder with `--mods FOLDER`, or import the package in the Mods panel. Content converted from a
game you own is for your own use, so don't commit or share it.

For the web game itself (running it, its scripts, its features) see
[LibreCorsa's README](https://github.com/librecorsa/librecorsa#readme).

## Licence and credits

- **Code** is under the [GNU Affero General Public License v3.0 or later](LICENSE), as LibreCorsa's is.
- **The name and logos** are LibreCorsa's and are not covered by that licence: see the [trademark policy](TRADEMARK.md).
  They are used here with the permission of LibreCorsa's author.
- **LibreCorsa** is by [Alp Yalay](https://github.com/KhazP) and its contributors. Everything this port does, it learnt
  from their code.
- **The native code includes** ports of V8's maths functions (BSD, `native/third_party/v8-math`), of Chromium's Web
  Audio (BSD 3-Clause, `native/audio/LICENSE.chromium`), and of Adam D.'s gamepad assist and force-feedback ideas
  (MIT), and CORE-MATH's correctly rounded functions for physics V4 (MIT, `native/third_party/core-math`). It uses
  doctest (MIT) for its tests and the Geist Mono and Chakra Petch fonts (SIL Open Font Licence).
  The menus' sounds are LibreCorsa's, made with Earshot (MIT) and free for any use.
- **The test car**: the Bonneville's model is by everhard (CC BY 4.0), ported by Street Corsa Mods (CC BY-NC-SA 4.0).

Full attribution is in [CREDITS.md](CREDITS.md), and the libraries the native code uses are listed in
[native/README.md](native/README.md).
