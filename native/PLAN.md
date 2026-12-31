# Native desktop port: plan

A port of the browser game to a native application in C++ with **Qt 6** (window, menus, HUD), **Vulkan** (3D) and
**SDL3** (wheels, pads, force feedback, audio). Linux first, with nothing that blocks Windows and macOS.

Baseline: commit `0497b3c3`, scanned 15 December 2026. Line counts below are from that commit. Dependency totals follow
value imports from the entry file, so they are approximate.

Status marks: `[ ]` to do, `[~]` in progress, `[x]` done, `[-]` skipped. Update this file in the commit that finishes a step.

**This file is kept short.** A finished step says only what it is, what it left out and where the port differs from the
web on purpose. How each step was built, checked and measured, up to 9.8, is in the long version:
`git show 0a1ea0163:native/PLAN.md`. Later steps: put that in the commit message.

## 1. The short version

- **This is a rewrite guided by the web code, not a conversion.** `src/` holds about 390,000 lines of TypeScript. A
  good part of that is website, browser workarounds and admin pages we don't need, but the rest is still large.
- **The physics can be ported safely.** The game already runs it in a Web Worker behind a plain-data interface, with no
  page or DOM involved. It also runs from a terminal, so the web version can produce reference results to test against.
- **The renderer is the biggest job and the least mechanical one.** There is no shortcut from Three.js to Vulkan. The
  existing WebGPU path is the one to follow, because its passes map much more directly to Vulkan than the WebGL path's.
- **We go for a thin, drivable slice first:** one car, one flat track, the G29 with force feedback, a basic HUD. Every
  other feature is added to something that already works.

## 2. What is in the codebase

| Area | Where | Size | What happens to it |
| :-- | :-- | --: | :-- |
| Simulation worker and everything it imports | `src/lib/sim/runtime/sim-worker.ts` | 85,000 lines, 181 files | Port to C++ |
| of which the rigid-body car alone | `sim/f12026-car/VehiclePhysics.ts` | 22,000 lines, 36 files | Port first |
| Rendering | `src/lib/render/` | 124,000 lines | Rewrite for Vulkan |
| of which the WebGPU path | `src/lib/render/webgpu/` | 48,000 lines (33,000 are clouds) | The reference for ours |
| HUD | `src/components/hud/` | 44,000 lines, 15 layouts | Rewrite in QML, a few layouts at a time |
| Menus, settings, career, UI kit | `src/components/` | 34,000 lines | Rewrite in QML |
| Frame loop and session | `src/lib/drive-session.ts` | 9,900 lines in one file | Split up, don't copy |
| Input | `src/lib/input/` | 14,000 lines | Keep bindings and force shaping; SDL3 replaces device access |
| Networking | `src/lib/net/` | 9,100 lines | Port late |
| Translations | `src/i18n/messages/` | JSON per language | Reuse the files as they are |
| Verify suites | `scripts/verify/` | over 300 | Source of test cases |

**Not ported:** the site's pages, admin, press and stats, the service worker and install prompts, browser notices, touch
controls, the `android/`, `apple/` and `launcher/` wrappers, and `cloudflare/` (the server stays as it is).

**Useful facts found in the scan**

- The physics takes little from Three.js: mostly `Vector3`, some `Quaternion`, `Matrix4`, `Box3`, and mesh buffers as input.
- Its ground test is the project's own XZ triangle grid, not a library, so no physics engine is needed.
- Physics is a fixed 2 ms step with four sub-steps. A worker tick is 4 ms.
- Models are GLB with `EXT_meshopt_compression`, `KHR_mesh_quantization`, WebP and KTX2/Basis textures. Sound banks
  are Ogg Vorbis and WAV.
- Force shaping (`input/ffb-shaper.ts`) has no browser dependency and can be ported directly.
- Atmosphere, clouds and post effects build on MIT and zlib licensed libraries, so their shaders can be adapted with credit.

## 3. Checked on this machine

- Qt 6.12, SDL 3.4.20, Vulkan 1.4 headers, GCC 16; Radeon RX 6600 with RADV.
- **G29** through SDL3 without its video: steering is axis 0, clutch 1, throttle 2, brake 3; released pedals are at the top
  of their range. Until an axis first moves, Linux reports a false 0, which we ignore. 500 forces a second, the most its USB
  connection takes; a positive level pulls left. How many reach the motor is not measured.
- **Sound**: SDL3 through PipeWire, 512 samples (11 ms) at a time, on its own thread. Delay from pedal to ear not measured.
- **DualShock 4** over Bluetooth, read by SDL3. Its rumble, light bar, gyro and touchpad are not tried yet.
- **Math**: the C++ library's `sin`, `exp`, `atan2`, `hypot` and others differ from JavaScript's in the last bits for 3 to
  34 % of inputs, so V8's own code is compiled in (`core/jsmath`). `pow` is the system's, as in V8: identical with glibc,
  its last digit differs now and then on Windows, not checked on macOS.
- **Determinism**: the web's physics is bit-identical on every run (Node 26.12), with no random numbers or clock reads.
- **Qt Quick over our renderer** works on Wayland and X11. Not tried: screens scaled by fractions, text entry with an input
  method, touch.
- **Not checked yet**: a real Windows (only Wine), and macOS.

## 4. Decisions

| # | Decision | Why |
| :-- | :-- | :-- |
| 1 | C++20 for everything, physics included (confirmed 15 December 2026); CMake presets, Ninja. All native code in `native/` | The web game stays untouched and keeps working as the reference |
| 2 | **Qt owns the window and events. SDL3 never opens a window**: it does joysticks, haptics and audio only | Two libraries both owning windows and events is the classic way this combination fails |
| 3 | Our own Vulkan 1.3 renderer on a `QWindow`. QML is drawn to a texture with `QQuickRenderControl` and laid over the 3D | We keep control of frame pacing, HDR, triple screens and VR. **Confirmed in step 1.3**; the fallback, our scene drawn under a normal `QQuickWindow`, is not needed |
| 4 | The simulation is a plain C++ library with no Qt, SDL or Vulkan | Tests run from a terminal, as the web version's do |
| 5 | Physics in `double`, on its own thread, with a project math header in place of `std::sin` and friends | JavaScript numbers are doubles, and results must not change with compiler or system |
| 6 | Port physics against recorded traces from the web version | Finds the exact function and step where we differ |
| 7 | GLSL compiled to SPIR-V at build time | The tool is already installed, and the reference shaders convert to GLSL |
| 8 | Own audio mixer on an SDL3 audio stream | The game's sound is a graph of gains, filters and loops; it is easier to match than to bend an engine to it |
| 9 | Use the existing data formats unchanged: `track_data.json`, `mod.json`, sound manifests, message files | Content and mods work in both versions |

**Alternative rejected:** keep the TypeScript simulation and run it in an embedded JavaScript engine. It would drive
sooner, but leaves two languages and a garbage collector in the real-time path.

## 5. Structure

```
native/
  PLAN.md
  CMakeLists.txt, CMakePresets.json
  core/       math, JSON, files, logging               (no Qt, SDL or Vulkan)
  sim/        physics, cars, AI, race rules            (no Qt, SDL or Vulkan)
  content/    GLB, textures, tracks, mods, sounds
  render/     Vulkan renderer and shaders/
  audio/      mixer and car sound, on SDL3
  input/      devices, bindings, force feedback, on SDL3
  app/        Qt program, session, qml/
  tests/      unit and trace tests
  tools/      trace recorder (TypeScript), trace viewer
```

| Thread | Work |
| :-- | :-- |
| Main | Qt events, QML, session logic |
| Simulation | 250 Hz tick of two 2 ms steps; wheel input read and force sent here |
| Render | Vulkan recording and present, from the last two simulation states |
| Audio | SDL3 callback; no locks or allocation |
| Workers | Loading and decoding |

## 6. Constraints to settle

1. **Most cars and circuits are not available to us.** The hosted models are encrypted and only official builds get the
   key. We won't extract it. Development uses the **Test Pad** (CC0) and the **1958 Bonneville** (CC BY-NC-SA, marked as a
   test fixture), both in `test-content/`. The LC26 and LC25 are published unencrypted and can be fetched for
   development. RISE Motordrome is all rights reserved. Shipping any of these in our app needs its own permission check.
   LibreCorsa's owner said on 2026-12-30 that its own cars and circuits may be used in this project; how the files come to
   us, whether we may pass them on, and which of them are other authors' is still to be settled. We still don't extract
   the key.
2. **The name.** The intended public name is **librecorsa-desktop**. [TRADEMARK.md](../TRADEMARK.md) allows it for this
   repository while it is a development fork. Offering builds to players under it needs the owner's written permission
   (contact@alpyalay.org), because the policy covers changed versions and names close to LibreCorsa. **No public build
   until that permission is in writing, or the port has another name.** The logos need the same permission.
3. **The licence.** The code is AGPL-3.0-or-later, so this port is too. Qt, SDL3 and the Vulkan libraries are compatible.
4. **Online.** Don't connect to librecorsa.org's boards or races at set times without the owner's agreement: a physics difference
   would put unfair laps on them. Its owner agreed to our using their room server (2026-12-31), which is taken as private rooms
   only. Develop against a local copy of the server.
5. **The web game keeps moving.** We port from the baseline commit, and take upstream physics changes in deliberate batches
   by moving the baseline and recording the traces again.

## 7. The steps

Each step is one sitting and one commit, and ends with something you can run. Size is relative: S, M, L.

Unless a step says otherwise, what is only arithmetic was compared with the web's own code to the last bit
(`tools/*-reference.ts`), and pictures were compared by eye beside the web's.

### Milestone 0: reference and skeleton

- [x] **0.1** Skeleton: CMake, presets, sanitizers, tests
- [x] **0.2** Trace recorder ([`tools/trace-recorder/`](tools/trace-recorder/README.md))
- [x] **0.3** Determinism check (`record.ts --check`)
- [x] **0.4** `core/jsmath`: 21 functions, no differing bits
- [x] **0.5** Trace comparer ([`compare.ts`](tools/trace-recorder/README.md#comparing-two-traces))

### Milestone 1: the three libraries together

- [x] **1.1** Qt window with a Vulkan swapchain (`--self-test`)
- [x] **1.2** Triangle, depth, shader build, GPU timings (`--timings`)
- [x] **1.3** QML over the 3D; confirmed decision 3. The interface gets each event first, the scene those it doesn't take
- [x] **1.4** SDL3 devices without video
- [x] **1.5** SDL3 audio stream
- [x] **1.6** G29 constant force test, with a force limit and a stop key

### Milestone 2: see the car

- [x] **2.1** GLB loader
- [x] **2.2** Scene drawing: PBR, sun, sky, HDR, GT7 tone mapping
- [x] **2.3** `track_data.json` and track geometry
- [x] **2.4** Test Pad road, kerbs, grass, barriers
- [x] **2.5** A recorded trace played, with chase and cockpit cameras

### Milestone 3: physics

- [x] **3.1** Vector, quaternion and matrix types with Three.js's order of operations
- [x] **3.2** Tyres. Left out: `ac-tyre.ts`'s own tyre (the LC26's old engine only). `docs/physics/*.csv` are older than the
  web's present tyres and miss them by up to 7 %, so the tests compare with its code
- [x] **3.3** Suspension, brakes, hydraulics, steering torque, aero frame. Left out: roll centre and blended camber, scrub and
  trail (the LC26's old engine), the `?ffbtrail=linear` switch
- [x] **3.4** Ground and wall queries, surface table
- [x] **3.5** Car configuration, the Scirocco (`tools/export-car.ts`) and the `physics.json` patch. Refused with a message:
  hybrid and electric drive, moving wings (turbochargers came with 6.7)
- [x] **3.6**, **3.7**, **3.8** `VehiclePhysics`: body and wheels; tyres, drivetrain, brakes; heat, wear, damage, barriers
- [x] **3.9** `sim/driven_car`: a car with its driver on a circuit. Left out, as no car that can be loaded has them: ABS maps of
  endurance cars, the dial for slides, what hybrids and moving wings need
- [x] **3.10** `sim/drive_thread`: one step every 2 ms, handed to the drawing without locks; an hour without a missed tick

### Milestone 4: first drive

- [x] **4.1** Keyboard and gamepad. Left out: mouse, touch, tilt and gyro steering
- [x] **4.2** G29. Left out: a player's own lock for a car, pausing when the wheel is unplugged
- [x] **4.3** Force feedback (`sim/ffb_shaper`, `sim/drive_force`, `input/force_buzz`). It lets go when paused, when frames stop,
  on autopilot and on exit. Left out: the web's kerb fallback by surface, the hardware damper. With the car still, a
  centred wheel keeps pulling while the tyres stay twisted: the web's behaviour, kept
- [x] **4.4** Sound: a small Web Audio of our own, ported from Chromium 157 (`audio/`). Not played, as for the web's player car:
  the engine heard from ahead, the driveline's and electric machine's loops. Left for
  milestone 10: kerb roar and rumble, the stereo panner
- [x] **4.5** Basic HUD (Blade)
- [x] **4.6** Pause, restart, quit, saved settings: the web's `bugesera.settings.v1` in `settings.json`, the rest of the file kept

### Packaging

- [x] **P.1** Flatpak `io.github.escarneiro.LibreCorsaDesktop` (`packaging/flatpak/`), KDE runtime 6.11 with SDL 3.4.20
- [x] **P.1b** AppImage (`packaging/appimage/`), built by hand in Docker on AlmaLinux 9; first release `native-0.1.0`
- [x] **P.1c** Windows zip (`packaging/windows/`), cross-compiled with MinGW-w64 and tried in Wine only: wheels, gamepads, sound and
  Direct Input force feedback on a real Windows are left

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [ ] | **P.2** Built in CI on every tag, the bundle on GitHub Releases; then Flathub | S | A player installs it from the release page |
| [ ] | **P.3** Windows and macOS builds in CI, so portability doesn't rot | M | Both build and pass the tests |

### Milestone 5: game shell

The web version's menus in QML, over the live scene, from `docs/DESIGN.md` and `src/components/`.

- [x] **5.1** Design tokens and parts; `--kit` shows them all, as the web's `/kit`
- [x] **5.2** Focus and navigation for mouse, keys and gamepad (`app/focus_nav`, `input/menu_pad`)
- [x] **5.3** Title menu over the live scene; the test panel is behind `--dev`
- [x] **5.4** Settings; the rows come from the web by `tools/export-settings-rows.ts`. The port's own: Window mode (F11, Alt+Enter,
  `desktop.windowMode`). Keys of our own are under `desktop.*`, which the web's rules leave alone
- [x] **5.5** Car and circuit browsers, over the built-in content and folders of mods (`--mods FOLDER`). A mod's id is kept in the
  favourites, which the web's reader drops
- [x] **5.6** Garage: setups, saved setups, share codes, import and export, electronics' dials (`sim/car_setup`, `sim/setup_sheet`,
  `content/garage_file`, `content/setup_share`). Left out: factory setups, slip-angle TC, hybrid dials (no car has them), the
  pause menu's own car browser, the tyre card's tooltips and the card on the title screen
- [x] **5.7** Track map in the HUD (`hud/hud_map`)
- [-] **5.8** Translations: the 13 languages, read from the web's own `src/i18n/messages`; done when every text has its key and
  the language changes live. Size M. Skipped for now at the user's wish (2026-12-21); the port is in English

### Milestone 6: real content

Committed tests use made-up models only; the imported circuits and cars in `public/mods` are tried locally.

- [x] **6.1** A circuit's own model (`content/circuit_model`). Left out: venue files split by layout (hosted circuits only)
- [x] **6.2** Ground from the model, the drawn road fitted to it, seams filled. Left out: `drawn-surfaces.ts` (hosted circuits only)
- [x] **6.3** Walls from the model. Left out: the hosted circuits' tables of pit limit lines and box strips
- [x] **6.4** The pit road's ground and walls (`content/pit_road`)
- [x] **6.5** Liveries (`content/car_livery`). Other than in the web: a file that can't be read leaves the model's own paint, not
  the last livery's. Left out: painted-atlas and procedural liveries (the game's own cars)
- [x] **6.6** KTX2 textures (Basis Universal 1.50 in `third_party/basisu`); in liveries too, which the web can't read
- [x] **6.7** Cars on the R33 JGTC and R32 JTCC bases: turbochargers, aero by ride height, four driven wheels, compounds, aero packages.
  **Left out of the garage, for the first car that needs it: wing trim steps, gear sets and cooling, `staticToeDeg`,
  `rebaseSavedFuel`, bars that come off in a sheet.** Also the web's boost gauge and the compound's colour on the drawn tyres.
  Other than in the web: after a change of compound the sheet shows the pressures the car has, and those the player set
  stay; a mod car's rev lights and shift cue follow its own shift point, not its base's
- [x] **6.8** Caught up with upstream's `main` of 2026-12-18 (`0c8c1a1db`), the reference since then. The Scirocco's sheet
  lost rows with it; `--full-garage`, our own, has them back. Of our own: Drive waits for something still loading. Left out:
  what only other cars need (motorcycle gearbox, `progressiveRate`, `gasCurve`, `upshiftClutch`, `liftNormalToAir`, plank
  contact, the rear tyres' own wear, `tcSoundMinKmh`, `windGain`, `lockstep`), the counter of hard wall hits, the hint for a
  wheel on its start-up USB id, the menus' fourth sound set (made in the browser) and cues that nothing here brings about
- [x] **6.9** The circuit importer fixed, fully automatic, judged on Assetto Corsa's own physics meshes; also on the branch
  `fix/importer-spa`, for upstream. Left for later: the test course's tunnel (inner edge at about 5,000 m) and strips by
  its banking's walls up to 0.3 m under the drawn ones; two jolts on Monza 1966's oval bridge (6,991-7,005 m)
- [x] **6.10** Gear lever shifts, which the web doesn't have. Cars imported earlier need importing again; the paddles don't move yet
- [x] **6.11** Bumper and hood cameras. The hood view is the port's own, worked out from the body; the web would read
  `"camera": "hood"` as no choice
- [x] **6.12** Brake lights and other lamps that mods list (`content/car_lamps`, `content/car_signals`)
- [x] **6.13** Instruments: digital dashes, shift lights, odometers, needles (`content/car_dash`). Other than in the web: needles
  follow a `curve` of our own, and an odometer's figures lie where CSP places them. Dark as in the web: clock, water and
  ambient temperature, boost and race position. Left out: scriptable screens (`extFx.displays`), the wheel screen's
  pop-ups and DRS sign, the hosted cars' own dashes, speed from the driveshaft, pulsed rev counters, needles for oil
  pressure, battery and clock, a needle that keeps the maximum

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [ ] | **6.14** An importer check for upstream (it was 6.8's part 3; an outward change, offered to the web project's owner beside the pull request of 6.9: the user decides on both, and nothing here needs it): after building, the importer compares the circuit's drawn road with the ground the cars drive on, as `tests/probe_slope_test.cpp` does, and warns or fails past a few centimetres, naming the stretches and the setting that likely fixes them (banking or crests). Today it says nothing, and its AI laps pass on a ground up to 1 m below the drawn road (test course and RISE on its defaults) | S | The importer flags the test course and RISE built on its defaults, and passes them with their settings |

### Milestone 7: graphics

The reference is upstream's `0c8c1a1db` at its High setting; Ultra's extras come last, if at all. Each effect can be switched
off. What is left out for a reason that may pass is in the table after this list.

- [x] **7.1** The sun's shadows (`--shadows none|even|soft`). The web's kept maps of what stands still (`static-shadow-fit.ts`)
  aren't ported: nothing needs them yet
- [x] **7.2** Trees and leaves. Left out: `scenery-instances.ts`, `scenery-detail.ts` (RISE Motordrome's sealed files)
- [x] **7.3** Graphics settings: Low, Medium, High, render resolution, sharpen
- [x] **7.4** Road and ground, tyre marks, rubber. Left out: the slightly softer light on rough concrete
- [x] **7.5** After-effects. Other than in the web: a bridge's thick, many-sided cables aren't taken for wires
- [x] **7.6** Paint and glass; no metal flake, as upstream took it out as a fault (`c9e99c29c`). Other than in the web: dirt is measured
  from the road under the wheels, not from the car's lowest point, which left the Scirocco always clean
- [x] **7.7** Live reflections. A broken pixel is made black before the blurring, or the whole car would go black
- [x] **7.8** Wheels, tyres, stand-in driver and cameras. Other than in the web: a rim made of several parts on a straightened
  wheel still blurs; the port starts behind the car, not in the T-cam
  Since 2026-12-30 the views behind the car no longer bob on kerbs (the web's: 18 mm at 15 Hz at any speed, so that even a
  car standing on a kerb seemed to shake); the Camera shake setting's own rattle on kerbs, which grows with the speed, stays.
- [x] **7.9** Mirrors, the car's and the HUD's. The player's own car is in neither, as in the web
- [x] **7.10** Time of day and the physical sky. Drives start at midday, as in the web. Other than in the web: the sky's tables
  come with the program (`render/atmosphere.bin`), and haze goes on under a circuit's start height
- [x] **7.11** Night: headlights and the lamps mods list. Other than in the web: lamps listed in the cabin or in the middle of the
  car are passed over, and a colour listed as dim doesn't dim the beam. Left out: masks of the glass (LibreCorsa's own cars)
  Since 2026-12-30 the other cars' headlamps light the circuit too (`opponent-beams.ts`): the nearest 2, 4 or 8 by preset
- [x] **7.12** Particles (`--effects`), exhaust flames and smoke. Other than in the web: marks beside the road darken with the day,
  flames thin out towards their tip, smoke is soft puffs
- [x] **7.13** Rain: weather, wet road, falling rain, spray, windscreen. Other than in the web: wipers wipe where the car's own go,
  "windscreen" in a part's name doesn't make it a screen, nothing inside a closed car looks wet from the seat. The visor of
  an open car was only tried on a closed one
- [x] **7.14** The racing line on the road. Other than in the web: marks already passed go back to their zones' colours at once
- [x] **7.16** The crowd (`--crowd-flashes`). Other than in the web: it keeps moving in a pause, and nobody flashes by day
- [x] **7.15** Clouds (`--cloud-seed N`), after the web's WebGPU version, as its WebGL one has the sun's shadows wrong. Mirrors and
  reflections have none, and get a grey sky under a closed one. Moving clouds show a faint pattern, as the web's do

### Left out of milestone 7, kept for later

None of it is a step yet; the last column says where it fits best.

| What | From | When |
| :-- | :-- | :-- |
| The importer's guess at wipers names the Scirocco's rear one. In the web too | 7.13 | With the importer; the car must be imported again |
| Automatic quality | 7.3 | If a weaker card asks for it |
| The gear shift paddles don't move | | Any time |
| The driver's visor's coloured film, a screen in place of a mirror, sparks off a car's floor | 7.8, 7.9, 7.12 | With the first car that has them |
| The circuits' own lights, and rain in them; three circuits' colour looks | 7.10, 7.11, 7.13 | With LibreCorsa's own circuits, if their owner allows it |
| Ultra: finer shadow maps, particles and drops moved by the graphics card, wakes and splashes in puddles, sheets of water, dirt and insects on the glass with tear-offs, shafts of light and swirls in the clouds | 7.1 to 7.15 | Only if wanted: the port follows High |

### LibreCorsa's own circuits

Asked for by the user (2026-12-31): the web's own circuits and cars become the game's default ones. What they need of the
drawing that converted ones never did, tried on the Nordschleife (github.com/librecorsa/nordschleife):

- [x] **C.1** Colours at a model's vertices (`COLOR_0`): its ground has no other and was white. Models without them are drawn
  by the same shaders as before
- [x] **C.2** The scenery files beside a circuit's model (`mesh.scenery`): forests, each tree's mesh drawn once for all that
  are in the picture (`content/scenery`, `render/scenery_view`, after the web's `scenery-instances.ts`, `lod-fade.ts` and
  `leaf-shading.ts` of `bac648e5e`): plainer trees further out, changed one by one or by tiles, shadows, mirrors, fewer on
  Medium and Low. A file that can't be read is left out with a message. Left out: cities, light through the leaves, the
  crowns' own ambient light, trackside cameras moved out from behind the trees, the detail of plain meshes in such files
- [x] **C.3** Six circuits that come with the releases: the Nordschleife, Madring, Yas Marina, Mugello, Town13 and RISE Motordrome.
  Their files are never in git: `packaging/content/pack.py` makes their packages from `def-content/` on the maintainer's disk
  (Mugello's sign logos painted out), and the release builds take them in and stop when one is missing. The Credits panel
  names their authors, licences and sources from the packages themselves. A player's own copy of one counts before it.
  For them: `mesh.ownGround`; meshes without normals; nodes that a file's scene leaves out aren't drawn; and Town13's city
  (`content/scenery`, `content/city_streets`, after `city-scenery.ts`, `city-road-texture.ts` and `road-closures.ts`): 28,000
  houses, lamps and trees, each with its own level, merged models for their shadows, barriers where streets end. Left out of
  the city: its traffic lights, lit windows and street lamps at night, traffic, people, see-through glass, and the light its
  houses keep from the streets
- [ ] Not begun: a circuit's own meshes with levels (`attachCircuitTiles`; the Nordschleife draws both at once now); the five
  cars that come with the releases; downloading the rest

### Milestone 8: racing

A race runs on the simulation's thread and is compared with the web's field run in Node (`AiOpponentField`). The web's own
field is made of its hosted cars; here it races with the test car and the player's converted ones.

- [x] **8.1** The driver's view (`sim/driver_seat`, `sim/driver_head`): field of view, seat, neck, helmet camera. Left out: the hint
  about the seat on a car's first drive (`SeatPrompt`)
- [x] **8.2** One's own keys and buttons (`content/bindings`, `app/control_bindings`). Keys go by their place on the keyboard. The web's
  defaults, but for the port's own gamepad layout (pedals on the right stick) and overlays on F9 and F10. A wheel's buttons are
  in `desktop.wheelButtons`, as SDL numbers them otherwise than a browser. Other than in the web: beside a wheel a gamepad's
  buttons that don't drive still work. Left out: the drawing of a gamepad with its actions (`PadMap`)
- [x] **8.3** The in-car menu and the extra switches (`input/mfd`, `content/car_extras`). Other than in the web: a wing that would
  move what a switch opens stays still. Left out: Energy, drive modes, `presetWetTc`, `presetNotice`
- [x] **8.4** The pit lane, stops and tow (`sim/pit_lane`, `sim/pit_stop`, `sim/car_recovery`; `--pits METRES`). Left out: retiring,
  the web's fence between a circuit's layouts
- [x] **8.5** Damage (`sim/car_damage`, `--crash front,14`) and the flying start. Other than in the web: a bent bonnet leans to
  one side. Left out: damage on LibreCorsa's own dashes, what shakes with the engine, seat belts, the key for a flying lap (L)
- [x] **8.6** Many cars in the picture (`render/car_field`, `--field 20[,ID,ID]`). Other than in the web: far cars are the same parts,
  plainer, switched at once and not faded. Left out: the others' own dashes, which are dark
- [x] **8.7** Cars against cars: contact and wake (`sim/cars_together`)
- [x] **8.8** The computer's drivers (`sim/computer_drivers`). Left out: plans of a whole lap (`aiPlan`, `ai-mpc.ts`), which no car here
  reaches
- [x] **8.9** Traffic (`sim/racecraft`, `sim/traffic_plan`). Left out: what only cars with a drive plan do
- [x] **8.10** The race (`sim/race*`, `app/race_model`). Other models among the opponents have only `--field`
- [x] **8.11** The start: standing, by the clutch, rolling; the circuit's own lamps where it has some. Left out: tips before the lights
- [x] **8.12** The race on the screen (`hud/race_feed`, `qml/race/`). Main menu on the result is ours. Left out: the result's reveal,
  the card's halftone
- [x] **8.13** Race control: track limits, contacts, penalties. Other than in the web: a tow to behind the grid is no course cut.
  Left out: the rules of online races
- [x] **8.14** Flags and the virtual safety car (`sim/flags`, `--flags yellow`). Left out: the spotter's voice (10), SimHub outputs, online
  races' hazard flag. The panels at the posts cast no shadow and aren't in the mirrors
- [x] **8.15** Fuel for a race, rubber on the road, own forecasts, realism of tyres and rain. Left out: groove meshes don't fade with
  the rubber (`setGrooveRubber`), retiring from an empty tank's prompt
- [x] **8.16** The computer drivers' stops, required stops and compounds. Left out: qualifying tyres
- [x] **8.17** Qualifying. Other than in the web: the car waits until the others' usual lap is worked out. Left out: laps checked
  beforehand for the web's circuits, energy allowances
- [x] **8.18** The show: start camera, podium, results camera. Other than in the web: the start camera is there for any layout
- [x] **8.19** Calibrating any wheel, pedals, clutch and handbrake (`input/axis_calibration`), kept by USB numbers in
  `desktop.wheel*`; the gamepad's Input check. Other than in the web: a gamepad's axes are never taken for a wheel's. Left
  out: the web's table of other known wheels, its notice about a wheel in start-up mode, an axis used as a button

At its end, at Spa (1080p, High, RX 6600 at 2500 MHz): 4.57 ms a frame alone, 6.02 with 11 others, 6.47 with 20; the
simulation took 40, 284 and 438 µs of each 2 ms step.

**The web's ways, kept as they are; for upstream:**

- When two of the computer's cars touch, the first one's startled driver holds on to the second one's wheel (one buffer, 8.9).
- Two cars that come up together to one standing in the middle of the road can wait for each other for good (8.9).
- What a first touch breaks doesn't count in what is made of that touch (8.13).
- Cars behind one that never leaves the grid are set back every few seconds, and the yellow comes and goes (8.14).

Other cars' sound comes with milestone 10, except for the engine of those near by if a silent field proves too odd.

### The HUD

Asked for by the user on 2026-12-27, after comparing with the web at `0c8c1a1db`. All sixteen of its layouts are here.

- [x] **H.1** Blade whole. Its rev bar goes by a mod car's own rev lights, in the web by its base car's
- [x] **H.2** Inputs, force meter, strength for each car (`wheel.ffbPerCar`), Size, shift beep. Other than in the web: the trace stands
  still while the car waits; the HUD doesn't also grow by itself on large screens
- [x] **H.3** Gaps, radar, names over cars. Other than in the web: H hides the names too
- [x] **H.4** Lap summary, suspension card, notices. Left out: the web's fitting of the right tyres by itself
- [x] **H.5** Layouts as parts of their own (`qml/hud/HudLayout.qml`), Trackside, Minimal, the picker, Quick settings (a first page of
  Settings from the pause; in the web a tab). Left out of Quick settings: free and TV cameras, music, spotter, vibration
- [x] **H.6** The layout's editor (`hud.parts`, the web's form), with keys and pad too; it opens in a drive only
- [x] **H.7** Racing line, Endurance, Pit wall; what they read is worked out once in `app/hud_tables`
- [x] **H.8** GT-Like, F1-Like, ACC-Like. A silhouette stands where GT-Like has the passed car's picture
- [x] **H.9** TinyPedal, irDashies, RaceVision, Head to Head; credits in the picker and `THIRD_PARTY_NOTICES.md`
- [x] **H.10** Retro, Blocks, Grand Prix. Left out: Grand Prix's face for open cars and its card of driving aids

In all of them a car's three letters stand where the web has the driver's name.

Still to come with other milestones: the career's show and its row (9), the lap board, the players' list, names online and
"Lapped car ahead" (11). Not planned: the phones' HUD and touch controls; battery, boost, moving wing, DRS beeps and the F1
wheel's screen, until a car here has them.

### Assetto Corsa's cars as Assetto Corsa drives them

Asked for by the user (2026-12-27): imported cars spun, as the importer dropped systems without a word. Since A.2 an imported
car can drive otherwise than in the web; the game's own cars, and mods without a `desktop` part, stay the web's.

- [x] **A.1** The car's own traction control and ABS, from upstream's newer importer
- [x] **A.2** `desktop` in `physics.json` (`scripts/cars/ac-desktop-systems.ts`, `sim/car_control`), which the web passes over: static toe,
  EDL, the differential's lock, brake balance, rear steering, steering brake. Left out: moving wings (SLS, Audi), wings by
  angle and height, active roll bars
- [x] **A.3** A garage of its own for each imported car (`CarData::garageKey`; the web keeps one for all cars on a base)
- [x] **A.4** Spins at full throttle: nothing in the physics to mend; the trial's driver didn't catch the slides
- [x] **A.5** The user's Porsche, SLS, Exige and GT-R imported anew

For later (the user, 2026-12-30; not to be started unasked). A car's tyres heat and cool as its base's do: the importer
drops Assetto Corsa's eight heating values an axle (`SURFACE_TRANSFER`, `PATCH_TRANSFER`, `CORE_TRANSFER`,
`INTERNAL_CORE_TRANSFER`, `FRICTION_K`, `ROLLING_K`, `SURFACE_ROLLING_K`, `COOL_FACTOR`). On the Scirocco's, the Porsche is
still at 52 to 63 °C after ten minutes at Brands Hatch, best at 75 to 100: 5 % of its grip gone at first, 2 to 3 % then.

- [ ] **A.6** The tyres' heating from the car's own data. The two heat models differ, so match how fast a tyre warms up and
  where it settles, not the numbers: first a reference of Assetto Corsa's own warm-up. Check: Porsche, SLS and Exige get to
  their best temperature as there, and can overheat; the GT-R and the Audi, warm enough on their bases, as there too
- [ ] **A.7** The tyre's own name ("Hypercar road") in the Garage, and in every HUD layout, race and pit list in place of
  "Soft", which is only the first slot's name on a car with one tyre
- [ ] **A.8** Every tyre the data has: Street beside Semislicks on the SLS and the Exige (only the default is taken)
- [ ] **A.9** Upstream's V4 physics, tried on the local branch `trial/v4-physics`: with the aids off or low, the user found
  the GT-R and the Audi better on it, the Porsche and others in need of work. V4 lacks A.2's systems (the Porsche's and the
  Exige's) and drops the wings' settings on a car with an `rhMap` (the R33). To decide first: whether it comes at all, and
  in C++, as no Rust stays in the port; it still changes upstream (revision 10)

### The Mods panel

Asked for by the user on 2026-12-29, outside the milestones, and done. Two pages: **Import** (a .zip, a folder, or cars and
circuits of Assetto Corsa and Speed Dreams, circuits from Blender; the mods folder, `desktop.modFolder`) and **Installed**
(switch off, remove). Files are chosen on a list of our own (`PackageShelf.qml`), which works with a pad.

The converter is upstream's own import tools, bundled so that no npm is needed (`converter/bundle.mjs`), and run in programs
apart (`app/converter`). The player needs only a Python: `converter/prepare.py` fetches uv with it, and with that the Python
the tools are written for, their packages, and Node.js, which comes as a Python package. Two variables tell the tools they
run here: `LIBRECORSA_PYTHON` (used as it is, in uv's place) and `LIBRECORSA_BASES` (cars are put only on the vehicle models
this version drives, and a hybrid's electric motors are left out, with a warning).

Left out: the catalogue (packages offered for download), "Test", and starting with every mod off
(`?mods=off`). When the game is killed or crashes, a conversion ends only after the step it is at.

### Taken from upstream's newer Settings

Asked for by the user on 2026-12-29, outside the milestones, and done, from `99bcadb40`:

- Settings › Controls › Device: what drives, and what is plugged in. Upstream's choice only decides what its pages speak of:
  its wheel still drives whenever it is plugged in. Here it is what drives (`drivingDevice` in `input/controls`, kept as
  `desktop.activeDevice`), with Automatic, the way it was, as a fourth choice. Left out: the gamepad's button map and
  "Run setup", as there is no setup wizard.
- The HUD's settings as a category of their own: Layout, Instruments and Race messages.

Not taken, as not asked for: Wheel & FFB and Interface as categories of their own, the settings' search, Display's Screens.

### Milestone 9: laps, replay and career

The reference is still upstream at `0c8c1a1db`. Three parts that hardly need each other: the player's laps (9.1 to 9.5), the
replay (9.6 to 9.11) and the career (9.12 to 9.16). Within a part the order counts; the parts can change places. What is
only arithmetic (recordings, analysis, highlights, the career's rules) is compared with the web's own code to the last bit,
as before.

- [x] **9.1** Laps kept, in `laps/` beside `settings.json`, as the web's own `.json` files; practice only, and alone on the circuit. The
  delta starts from the kept best of the class driven, in races too (the web's knows only the session's). Laps say "Driver":
  there is no setting for the name yet. `sim/lap_plausibility` is ported but nothing calls it: the web puts only laps for
  its online boards to it, and its limits are the web's cars'
- [x] **9.2** The ghost (`--ghost FILE`), and laps to and from the web's files. A car that isn't there is shown as the player's. Left
  out: Ultra's outline round it
- [x] **9.3** Best laps, last races and the driver's totals. Other than in the web: another mod car's best lap is shown too
- [x] **9.4** The lap telemetry page, also for the last 20 laps driven here, a race's too. Other than in the web: left and right on the
  keys or a pad go along the lap, and the lines take the whole width
- [x] **9.6** The cameras beside the track (F8, and a view of its own in the settings) and the free camera (F7), in the drive and
  the replay. Other than in the web: which trackside places a wall or a tree hides is found once, as the circuit loads, so
  no camera changes its place in the first seconds
- [x] **9.7** The replay: the last 20 minutes of every car (`--replay SECONDS[,SPEED]`). As in the web, the replayed car lays no marks and
  its tyres don't smoke
- [x] **9.8** The replay on the screen (T, the pause, a race's result). Followed cars are heard with the player's own sound, and another
  model's windscreen shows no drops
- [x] **9.9** Flashback (F in the replay): driving on from its moment, in practice and in a race that is on. The car, the others, the race,
  the damage and the track limits go back as in the web (10 whole races with flashbacks equal it to the last bit), and the lap
  no longer counts
- [x] **9.10** Highlights: contacts, walls, overtakes, trips off the road, slides and the fastest lap, marked on the replay's bar and played
  one after another (N for the next). The same list as the web's in 300 made-up runs
- [x] **9.11** A stretch of the replay as a video with sound (the button beside Exit), drawn picture by picture without the
  interface, up to 1080p at 60 a second, by Qt Multimedia's FFmpeg (H.264 and AAC in an MP4, else a WebM). Other than in the web
  the sound is worked out beside the pictures, not recorded in a second pass; below 100 % render scale the video is enlarged
  plainly, without FSR. A build without Qt Multimedia, as the Windows zip, has no such button
- [x] **9.12** The career's rules, in `career/`: the ladders, seasons, rivals, objectives, both scorings, opponents who follow the
  player's pace, a round's tally, its result and another try at it, and the save (`career.json`, the web's own form). 160 made-up
  careers played to their end equal the web's at every step. Other than in the web, a damaged career is kept aside, not dropped
- [x] **9.13** The career's cars and circuits without their files (decided 2026-12-30): their names, lengths and outlines are built in
  (`career/catalogue`, from `tools/export-career-catalogue.ts`; RISE Motordrome's outline is not), careers are laid out over the whole
  ladder, and `Installed` alone says what is here. A trial file can put others in their places. The rounds are driven in 9.15.
  *Later, not a step yet:* fetching cars and circuits from a server on the web as they are needed (which server, what may be shared
  and how it is protected are open), and the physics that the hybrid, electric and moving-wing cars need
- [x] **9.14** The career's screens (Career on the title screen): all careers and past ones, a season's four pages, the ladder, the
  history and its dialogs. Side by side with 15 of the web's kit pages. Other than in the web: a series of the ladder opens in a
  dialog, not beside it, and "Practice" stands in the lap board's place. A round whose car or circuit isn't here can't be started

- [x] **9.15** A round driven: from the career's screen to its car and circuit (loaded for it, and never kept as the player's
  choice), a test day with its lap to beat, qualifying and the race on the round's own terms against the career's rivals, the
  championship in the pause menu and on the podium, the result filed at once, a restart for a mulligan, and a round left half way
  settled. The championship line equals the web's for 300 made-up results. Other than in the web, the restart key asks first, and
  "Back to career" stands in the pause menu too. Tried with stand-ins on the Test Pad only, as no career car is here

- [x] **9.16** The show before a round or a test day: title, the circuit drawn in 3D, a flight over it with the weather and the
  championship, the tyres, the grid two by two (or the entry list before qualifying, or the car on a test day), and the start's card.
  Space, a click or a button goes on, twice passes over all of it, Enter starts; Settings has a row for it. Its scenes, times,
  presses, cameras and the drawn circuit equal the web's to the last bit, and what it says of drivers and championship too. The drive
  waits under it. The podium and the race's cards have the drivers' names, numbers and dots, and the round. Silent until
  milestone 10; the player's own name waits for a setting of it. Other than in the web, long facts take a second line

9.5 is postponed by the user (2026-12-28).

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [ ] | **9.5** Telemetry over UDP for dashboards, SimHub and motion rigs (`telemetry-out.ts`), 60 a second in the web's format, sent by the program itself without a bridge; off until switched on, to this computer or one in the home network | S | The packets equal the web's for the same drive; a small listener gets them |

Left to milestone 11, as they need the online boards: time trials and the weekly challenge (`time-trial.ts`), the lap board and
its row in the HUD, other drivers' laps as ghosts, the career's board, replays of online races.

### Milestone 10: full sound (4)

The reference is still upstream at `0c8c1a1db`. As with the car's own sound, each voice is played by the web's code in Chromium
and by ours from the same chance, and the samples compared. Each step has its rows in Settings › Audio. Nothing of
librecorsa.org is fetched.

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [x] | **10.1** The kerbs (`CarAudio.ts`): roar on the side that is on them and rumble, and what the graph lacks for it: a stereo panner, waves by their harmonics, a node that moves a value. "Kerbs" row | M | The samples are Chromium's; two drives over kerbs, left, right and both, within 1e-6 of it. Heard by the user (2026-12-31), who found it terrible, here and on the web: the sound is now the port's own (`kerbRumble`), uneven blows in place of noise that swells with each ridge |
| [x] | **10.2** The rig (`contact-acoustics.ts`): the road's roar, dampers, rattle, brakes that squeal, stones in the wheel arches | M | Two drives over bumps, stones and hard braking, in a closed car and an open one, within 4e-7 of Chromium's. A replay's car is heard with the slips worked out for its tyres, where the web hears none. Not heard by a person yet |
| [x] | **10.3** Sound with a place: Chromium's panner (equal power and by the ears' own responses), distance, air | L | 84 made-up graphs, with voices all round the head, still and moving, equal Chromium's: by loudness to 4e-7, by the ears' responses to 6e-6. The program uses it from 10.4 on |
| [x] | **10.4** The other cars (`opponent-audio.ts`): the nearest eight by their own banks, Doppler, skids, touches; in the replay and in clips too | L | Five made-up fields within 2e-6 of Chromium's; with 20 cars the sound thread takes 10 % of a core, 6 % without them. Ours: a car without a bank (the Scirocco) is heard by the built-in loops, where the web leaves it silent, and a car followed in the replay by its own sounds. Left out as in the web: touches in a replay. Not heard by a person yet |
| [x] | **10.5** The spotter (`spotter.ts`, `flag-cues.ts`): three voices, the radio, the blue flag's call. Its rows | S | In a made-up minute and a half of traffic it calls what the web's does, frame by frame, and sounds within 3e-8 of Chromium. Not heard by a person yet, and its call of a blue flag not seen in a real race |
| [x] | **10.6** Music (`music-director.ts`, `bgm-controller.ts`): `audio/music_director` (what plays when), `audio/music` (the bags, crossfades, held places, the duck in a pause and under the engine, the show's cue), `audio/music_mix` (its sound, node by node), `audio/music_file` (files read as they play, by SDL_sound) and `audio/music_player`; `app/soundtrack` with the title screen's player, the notice of each piece, Settings › Audio › Music and each piece's switch, Quick settings, K. The files are the player's own, in `music/`: the soundtrack's by their ids, any others in its `menu`, `race` and `results`. The web's volume and pause ramps jump in Chrome where its comments mean them to ease (`cancelAndHoldAtTime` adds nothing once a ramp has ended): here they ease. Left out: the broadcast feed's rule (there is none) | L | Each decision of six made-up minutes equals the web's; the sound within 3e-7 of Chromium's, but for three moments of 3 ms where one fade cuts another short (2e-4); the files, the device's rest and the screens by tests of their own |
| [x] | **10.7** Engines from recorded sweeps (a bank's `granular` part, `granular-engine.ts`): `audio/granular`, the player's car only, as on the web; the others, and a bank with a sweep missing, play its loops. No bank here has sweeps: tried with a made-up one | M | A made-up bank plays as in Chromium |
| [x] | **10.8** The whole milestone's check: the sound thread's cost, gaps, memory, sanitizers. asan and tsan clean; at Spa with 20 cars, music and spotter the sound thread takes a tenth of a core (music and spotter: nothing measurable) and memory stays at 850 to 910 MB. `--timings` says the gaps too | S | No gaps with 20 cars, music and spotter |

### Milestone 11: online

The reference is still upstream at `0c8c1a1db`, which speaks version 7 of the wire format (this plan first said 5). What is
arithmetic or a check on what comes in is compared with the web's own code to the last bit, as before. A room is for copies of this
program of the same version: its physics isn't the web's of today.

Everything is developed against the web's own server code on this computer (`cloudflare/`, run locally). Private rooms are opened
on librecorsa.org's server, as its owner agreed (constraint 4); the address is a setting. Nothing else there is used.

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [x] | **11.1** A car's state packet, about 90 bytes, several in one message, and the checks on one from outside (`net/car_packet`, `net/driver_code`; `state-codec.ts`, a part of `wire.ts`). JSON read and written as the browser does is shared now (`content/js_json`), and refuses what is nested without end. Nothing in the program uses it until 11.3 | M | 20,000 made-up packets, 10,000 damaged ones, each value at its limits and 40,000 names give what the web gives, refusals too |
| [x] | **11.2** The room's messages and the checks on them (`net/messages`, `wire.ts`): hello, the lobby and its settings, start, result, race control, rejoin; the grid from qualifying and which cars a room lets in (`net/race_grid`). Nothing in the program uses them yet | M | 169,000 messages of all 19 kinds, two thirds of them damaged, and 20,000 grids come out as on the web |
| [x] | **11.3** The connection: a room server by WebSocket, players directly by WebRTC (`online/`, by libdatachannel), codes and passwords, a lost server found again, and two players by hand without any server (`net/room_connection`). libdatachannel is built here at a fixed version, as openSUSE's own (made with libnice) crashes now and then when somebody leaves. Left out: the public PeerJS broker (the user's to decide). The server's address gets its place in the screens of 11.8 | L | Two players on this computer find each other through a small server of the tests' and through the web's own one run here (`LCD_ROOM_SERVER=`), and by hand; 80 runs, 20 at once, without a failure |
| [x] | **11.4** The netcode (`net/remote_cars`, `net/state_relay`; `multiplayer-sync.ts`, `state-relay.ts`): the senders' clocks found in ours, where a car is drawn now from what it said a moment ago, silent and faltering cars, programs started anew, one message a tick for all cars, the pace at which states leave. Nothing in the program uses it until 11.6. Left out: cars drawn a little late between two packets (the web's older way, which it keeps for its own computer drivers) | L | On 20 made-up networks (delay, jitter, loss, stalls, this program standing still, clocks put right, a server's bundles), and 200 in the wide run, 173,000 frames, each car is drawn where the web draws it, to the last bit. The web's bench itself needs a hosted circuit: its kinds of network are among these |
| [x] | **11.5** The room (`net/room`; `multiplayer-sync.ts`, `room-config.ts`): host and guests, ready, watching, race directors, settings that hold for all and are kept for the host's next room, versions and classes refused, guests sent away, the same driver back after a break, the host's clock, qualifying and the start told to all, big rooms by the server, those who watch seconds later. Nothing in the program uses it until 11.6. Left out: hosting computer drivers (11.9), numbers and teams (11.10), races at set times (11.14). Two faults of the web's are not copied: the stops a race required were forgotten when the room was opened again, and a car just let go came back for a picture if the server had sent it | L | Seven made-up evenings of the web's own rooms (two to nine players who come, go, watch, race, flood and cheat; 12,700 things heard and done), and 250,000 in the wide run, gone through here: each player says, sends, shows and is told the same |
| [x] | **11.6** The others on the road (`net/shared_road`, `sim/online_contact`, `sim/online_cars`, `app/online_session`; `mp-contact`, `online-contacts`, `contact-guard.ts`): their cars drawn, heard, named, in the mirrors, on the radar and in the replay, as several see-through cars at once where they are let through; each computer pushes its own car only, by where the other is now; who is let through (just put down, in the pits, behind a menu, a poor connection, a danger, another race) and fair play (the opening truce, rams). The room goes on behind a menu and in a hidden window. A car of a mod travels as a sign in the place of its livery's name (`net/car_sign`): who has that mod sees that car, everybody else one on the same physics. No screens yet: `--room-server ADDRESS` with `--room-host CODE` or `--room-join CODE`. Left out: damage from other players' cars and reports of contacts (11.7, 11.10) | L | 59,000 made-up touches and judgements equal the web's; made-up players on computers of their own, 48 ms apart, touch, lean and are let through (`shared_road_test`); a part of the self-test; two copies drove together by the web's own room server |
| [x] | **11.7** A race in a room (`net/room_race`, `net/result_book`, `net/race_desk`, `sim/own_race`; `multiplayer-race.ts`, `official-result.ts`, `lap-log.ts`, `lapped-ghost.ts`): the grid's half minute, lights on the host's clock (standing, by the clutch, rolling), qualifying, laps and order worked out by each computer, the official result by the host's book, a car back after a crash of its program, a race started again, watched by who came late, left alone or with its host. The older ladder of track limits (each third warning 3 s, then 5 s), which rooms use unless their host chose another, is ported with it. No screens yet: `--room-race PLAYERS,LAPS[,rolling|standing[,MINUTES]]` beside `--room-host`, and "Leave race" in the pause menu. Not copied from the web: a car back in its box a hair ahead of where the host had it lost a whole lap. Left out: race control, required stops and penalties to serve (11.10), computer drivers (11.9), a race on another circuit than the one loaded, the room's weather and hour, the times of qualifying on the screen (11.8), the spectators' cameras and delay (11.11), the hint of a lapped car ahead | L | 16 of the web's own races and 300 in the wide run (353,000 moments), as each of their computers saw them, come out the same; 200 drives judged by the older ladder too; two copies and the autopilot, standing, rolling and after a qualifying, race to the same result to the millisecond |
| [x] | **11.8** The screens (`app/room_model`, `qml/online/`, `net/lobby_view`; `MultiplayerPanel.tsx`): Multiplayer on the title screen and in the pause menu, host (with a code and password of one's own) and join, the lobby with its drivers, their connection, the host's settings, ready, the countdown, why one is out of a room, streamer mode, two players by hand, a TURN relay of one's own. The host's weather and hour over every circuit in the room (`net/room_weather`, `Weather::told`), the player's own back afterwards; the racing line as the room's rules have it; a race on another circuit than the one loaded, which is changed for it; a circuit of a mod has to be the host's own copy (`app/package_hashes`). The driver's name (`content/driver_name`): made up at first, as on the web, asked for before the first room, in Settings with the room server's address. The connection's five steps in GT-Like's running order. Without a server's address on the command line, `--room-host` and `--room-join` use the settings'. Faults mended: a guest outside a race went by their own setting for contact, not the host's (11.6), and no `wss:` server could be reached where the TLS library looks for certificates in a folder that isn't there (11.3; now the system's, by Qt). Not as on the web: no invitation link (the code is copied), the ping shown in the lobby before anybody drives, the circuit changed on the title screen only. Left out: computer drivers' rows (11.9), numbers, teams, stewards and required stops (11.10), watching and its delay (11.11), races at set times and safety rating (11.14), the broadcast's link, the last race's replay card, PeerJS's public broker | L | The host's and guest's weather over 12 of the web's evenings, and 400 in the wide run, the same to the last bit; names, codes in lines, steps and defaults as the web's; 19 packages' hashes as the importer's; two copies from the title screen to the grid on the local server, on one circuit and from another; the same once on librecorsa.org (2026-12-31) |
| [x] | **11.9** Computer drivers in a room, run by its host (`sim/room_computers`, `net/room_drivers`, `net/computer_cars`; `room-ai.ts`, `room-ai-roster.ts`, `room-ai-qualifying.ts`): up to six, in the host's car and other liveries of it, as many as everybody's program and the grid have room for. They go by the race's own clock and on while the host is paused (the weather stands then), race and touch everybody by the room's rules, burn fuel, stop and are wrecked; against another player's car only their half of a touch is worked out here, as between players. Everybody gets their cars as they get the players', and the host sees the real ones. In qualifying they don't drive: each gets a lap made from its pace and the usual lap of the host's car, which is measured beside the drive. "AI drivers" and "AI level" on the page, "AI" in the lobby, the order and the result. `--room-race 2,2,standing,0,4`. Three faults of the web's are mended in the reference and here: its drivers in a room never plan the stops the race asks for; one that was taken away still stirs the air and lays rubber; a guest's leap is looked for near its last place. Left for their own steps: the stewards on their contacts (11.10), watching (11.11) | M | 14 made-up races with them and guests are the web's to the last bit; two copies on a local server |
| [ ] | **11.10** Race control in a room: the stewards, the race director's calls and flags, required stops | L | Made-up incidents are judged as on the web |
| [ ] | **11.11** Big rooms through the server (over 8 cars), spectators and their delay | M | 20 made-up cars in a room |
| [ ] | **11.12** The boards: switches, the driver's key, laps sent and kept back while there is no network, their ghosts (`board-client.ts`, `board-queue.ts`, `leaderboard.ts`) | L | A lap driven here stands on a local server's board, and its ghost comes back |
| [ ] | **11.13** The board's screens and its row in the HUD, time trials and the weekly challenge, the career's board | L | Side by side with the web's |
| [ ] | **11.14** Races at set times (`race-schedule.ts`, the race server), safety rating, splits | L | A race every two minutes on a local server, driven by two copies |
| [ ] | **11.15** Accounts: signing in, names and the save on several computers. Last, as it is of use only with a public server | L | On a local server |
| [ ] | **11.16** The whole milestone's check: cost, memory, hours in a room, sanitizers, made-up messages by the million; the packages with the new library | M | Clean |

Decided for 11.8 (2026-12-31): rooms are on the web version's own server, whose owner agreed, with another address in Settings for who
runs their own; the public PeerJS broker isn't used. Open, for its owner: whether the TURN traffic they pay for may be used by this
program's players, the boards (11.12, 11.13) and races at set times (11.14). Left out: the web's public statistics, usage counter and live count.

### Later milestones

Split into steps of the same size when we reach them.

| Milestone | Contents | Needs |
| :-- | :-- | :-- |
| **12. Hardware** | Triple screens, HDR output, DualShock 4 and DualSense extras (rumble, light bar, gyro steering, touchpad, DualSense triggers), other wheel brands, OpenXR | 7 |
| **Packaging** | Linux Flatpak done (P.1, above); releases, Windows and macOS builds in CI so portability doesn't rot | 4, constraint 2 |

## 8. Risks

| Risk | What we do about it |
| :-- | :-- |
| The compositor may not hold us to the screen's rate. KWin 6.8.2 with Mesa 26.2.5 takes about 260 frames/s on 60 and 75 Hz screens though we ask for FIFO, and does the same with `vkcube` | Never take time from the frame count. Our own limiter (`app/frame_limiter.hpp`) holds us just above the screen's rate |
| Small numeric differences grow into different laps | Compare short traces and single functions first; `jsmath`; no fused multiply-add in `sim/` (`-ffp-contract=off`) |
| Qt Quick over custom Vulkan stutters or fails on Wayland | It didn't, in step 1.3. Each drawing waits for the graphics card, so move it off the main thread if a full interface gets slow |
| The renderer never feels finished | Milestone 7 comes after a drivable game; each effect is separate and can be switched off |
| Wheel hurts someone or gets stuck | Force limit, ramp-in and stop key exist before the physics drives it |
| Linux force feedback updates slower than 500 Hz | Measure in 1.6; average the samples to the rate the driver takes |
| macOS lacks native Vulkan | Use MoltenVK; keep to features it supports and check in CI |
| HUD scope: 16 layouts | Port one well (H.1 to H.4), then the others a few at a time (H.5 to H.10), the most used first |

## 9. How we work

1. One step at a time, in order within a milestone. Say "do step 0.1" to start.
2. Read the TypeScript for that step first, including its header comment and its `verify-*.ts` suite.
3. Port behaviour before improving it. Fixes that change results go in separate commits.
4. A step is done when its check passes and has been run, not when the code compiles.
5. Record decisions and surprises in this file.
