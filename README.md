<div align="center">

<img src="docs/media/desktop/banner-v2.png" alt="LibreCorsa Desktop" width="100%" />

</div>

A native desktop version of [LibreCorsa](https://github.com/librecorsa/librecorsa), the open-source racing simulator,
written in C++20 with Qt 6, Vulkan and SDL3. It runs on Linux first; Windows and macOS come later.

<p align="center">
  <img src="docs/media/desktop/chase.jpg" alt="The 1958 Pontiac Bonneville test car on the Test Pad, seen from the chase camera" width="100%" />
</p>

<table>
  <tr>
    <td width="50%"><img src="docs/media/desktop/cockpit.jpg" alt="The Bonneville from the driver's seat" /></td>
    <td width="50%"><img src="docs/media/desktop/corner.jpg" alt="The Bonneville coming out of a corner" /></td>
  </tr>
  <tr>
    <td align="center"><sub>From the driver's seat</sub></td>
    <td align="center"><sub>Out of a corner on the Test Pad</sub></td>
  </tr>
</table>

<sub>Pictures of the native program, drawn on its own Vulkan renderer.</sub>

> [!NOTE]
> **This is a fork of LibreCorsa, not the official game.** LibreCorsa's author has agreed to the name and to the
> project, but this port is made separately: report its problems here, not to LibreCorsa. The official game, which
> runs in a browser and has its own desktop app, is at [librecorsa.org](https://librecorsa.org/).

## Where it stands

**In development. There is nothing to download yet:** build it from source (below). The work happens on the
`feat/native-port` branch, step by step, following the [porting plan](native/PLAN.md).

The web game in `src/` is the reference. Each part is ported from its TypeScript and checked against it: the physics
replays recorded drives of the web version **to the last bit**, and the HUD, controls, force feedback and sound are
compared with what the web version gives for the same inputs.

What works now (milestones 0 to 4, "first drive"):

- **Drawing**: the car and the circuit on a Vulkan 1.3 renderer, with the web version's physically based materials, a
  sky baked into reflections, and its tone mapping; chase and cockpit views. A converted circuit that has a model of
  its own (stands, trees, kerbs, paint) is drawn from it, as the web version draws it.
- **Physics**: the web version's 500 Hz vehicle model in full (tyres, suspension, brakes, aero, gearbox, walls), on a
  thread of its own, and its autopilot.
- **Controls**: keyboard, gamepads (the DualShock 4 among them) and the Logitech G29 wheel, or another
  one once calibrated in Settings, with the web version's steering assist, pedal curves and force feedback.
- **Sound**: the car's engine and sound bank, played through a C++ port of Chromium's Web Audio, so it sounds as the
  web version does in Chrome; soft sounds in the menus, if you turn them on.
- **HUD**: the web version's default layout (Blade): speed, gear, rev lights, lap times, the delta to the best lap,
  and the circuit's map, whole or zoomed round the car.
- **Title screen** over the live scene, as the web version's (the logo, Drive, the circuit and car it starts with, and
  their panels and Credits), which keys, a gamepad and the mouse all work; the **car and circuit browsers**, as the
  web version's (search, filters with counts, sort, favourites), over the built-in car and circuit and the converted
  mods in your mods folder, a choice loading while the scene goes on and kept for next time, a mod car's
  **liveries** picked by their swatches; the **garage**, as the
  web version's, from the title screen and the pause menu (the car's setup sheet page by page, the electronics' dials,
  setups saved by name, share codes and setup files that work with the web version's, the live tyres and brakes, each
  change on the car at once and kept per car); the **pause menu**, a grid start
  and back to the title screen; the **settings screen**, as the web version's, from either (aids, gearbox, the keys',
  pad's and wheel's tuning, force feedback, the view, km/h or mph, °C or °F, bar or psi, volume), each change taking effect while driving and
  kept in the system's config folder in the web version's own layout; windowed or fullscreen (F11 or Alt+Enter), as
  it was left.

- **Weather and the hour**: rain, a wet and a drying road, clouds, and time that passes, all of which the car feels.
- **Races** against the computer's drivers ("Race AI"), in the player's own car, and pit stops. The race's rules, flags and
  full screens are still being added.

Not yet: replays, online play, other cars' sound, and the rest of the
game. The [plan](native/PLAN.md#later-milestones) lists the milestones still to come.

## Building and running

On openSUSE (other systems need the same libraries; [native/README.md](native/README.md) lists them):

```sh
sudo zypper install cmake ninja gcc-c++ qt6-gui-devel qt6-quick-devel qt6-quickcontrols2-devel \
    SDL3-devel vulkan-devel glslang-devel meshoptimizer-devel nlohmann_json-devel stb-devel libvorbis-devel \
    opusfile-devel libicu-devel libwebp-devel
cd native
cmake --workflow --preset default        # configure, build and run the tests
build/default/app/librecorsa-desktop
```

It needs a graphics card with Vulkan 1.3. It opens on the title screen: Drive puts you on the grid. `--player` starts
there straight away; `--autopilot` lets the autopilot drive; `--dev` opens the test panel instead of the title screen
(the scene's controls, the devices, the sound and force feedback tests). [native/README.md](native/README.md) has every option, the presets and the tests, and how to build
and install it as a Flatpak, on any distribution.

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
| Grid start | Backspace | Share (View) | Share |
| Autopilot, view, HUD | P, C, H | △ (Y) for the view, L1 (LB) for the HUD | △ for the view |
| Racing line, headlights (flash), mute | R, U (Y), M | L3 (LS) for the headlights | |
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

LibreCorsa's own cars and circuits are hosted on librecorsa.org and are not part of this repository; the port does
not use them. Mods converted into `public/mods/` are listed while running from the repository (and `--mods FOLDER`
lists another folder's); content converted from a game you own is for your own use, so don't commit or share it.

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
  (MIT). It uses doctest (MIT) for its tests and the Geist Mono and Chakra Petch fonts (SIL Open Font Licence).
  The menus' sounds are LibreCorsa's, made with Earshot (MIT) and free for any use.
- **The test car**: the Bonneville's model is by everhard (CC BY 4.0), ported by Street Corsa Mods (CC BY-NC-SA 4.0).

Full attribution is in [CREDITS.md](CREDITS.md), and the libraries the native code uses are listed in
[native/README.md](native/README.md).
