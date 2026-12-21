# Native desktop port: plan

A port of the browser game to a native application in C++ with **Qt 6** (window, menus, HUD), **Vulkan** (3D) and
**SDL3** (wheels, pads, force feedback, audio). Linux first, with nothing that blocks Windows and macOS.

Baseline: commit `0497b3c3`, scanned 15 December 2026. Line counts below are from that commit. Dependency totals follow
value imports from the entry file, so they are approximate.

Status marks: `[ ]` to do, `[~]` in progress, `[x]` done. Update this file in the commit that finishes a step.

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

| Check | Result |
| :-- | :-- |
| Toolchain | Qt 6.12, SDL 3.4.20, Vulkan 1.4 headers, GCC 16, CMake, Ninja, `glslangValidator`, validation layer: present |
| GPU | Radeon RX 6600 with RADV, Vulkan 1.4 |
| Wheel | Logitech G29, read by SDL3 without its video: steering is axis 0, clutch 1, throttle 2, brake 3, and released pedals are at the top of their range. Until an axis first moves, Linux reports a false 0, which we ignore. Force feedback works through SDL3 and the `hid_logitech_new` driver at 500 forces a second, the most its USB connection takes; a positive level pulls left. How many reach the motor is not measured |
| Sound | SDL3 plays through PipeWire beside Qt, asking for 512 samples (11 ms) at a time, on its own thread. The delay from pedal to ear is not measured |
| Gamepad | DualShock 4 over Bluetooth, read by SDL3 directly. SDL also offers its rumble, light bar, gyro and touchpad; not tried yet |
| Headless physics | `verify-test-pad` passes using only files in the repository: the LC25 laps the Test Pad in 41.566 s |
| C++ math against JavaScript | The standard library's is **not identical**: `sin`, `exp`, `atan2`, `hypot` and others differ in the last one or two bits for 3 to 34 % of inputs. V8's own code, compiled here, is identical (step 0.4) |
| `pow` | V8 calls the system's, and so do we: identical here with glibc, not checked on Windows or macOS |
| Determinism (step 0.3) | Bare vehicle and autopilot lap: bit-identical on every run, with no random numbers or clock reads. Checked on this computer with Node 26.12 only |
| Qt Quick over our renderer (step 1.3) | Works on Wayland and X11, on our device and queue. Drawing the test panel takes 0.4 ms of the main thread (1 ms at most), and only happens when it changes. Not tried: real screens scaled by fractions, text entry with an input method, touch |

**Not checked yet**

- Building and running on Windows and macOS.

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
2. **The name.** The intended public name is **librecorsa-desktop**. [TRADEMARK.md](../TRADEMARK.md) allows it for this
   repository while it is a development fork. Offering builds to players under it needs the owner's written permission
   (contact@alpyalay.org), because the policy covers changed versions and names close to LibreCorsa. **No public build
   until that permission is in writing, or the port has another name.** The logos need the same permission.
3. **The licence.** The code is AGPL-3.0-or-later, so this port is too. Qt, SDL3 and the Vulkan libraries are compatible.
4. **Online.** Don't connect to librecorsa.org's boards or races without the owner's agreement: a physics difference would
   put unfair laps on them. Develop against a local copy of the server.
5. **The web game keeps moving.** We port from the baseline commit, and take upstream physics changes in deliberate batches
   by moving the baseline and recording the traces again.

## 7. The steps

Each step is one sitting and one commit, and ends with something you can run. Size is relative: S, M, L.

### Milestone 0: reference and skeleton

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [x] | **0.1** `native/` skeleton: CMake, presets, warnings, sanitizer build, test runner, `.gitignore` | S | `ctest` runs one passing test with GCC and Clang |
| [x] | **0.2** Trace recorder in [`native/tools/trace-recorder/`](tools/trace-recorder/README.md): runs the web physics and writes every 2 ms step. Scripted manoeuvres run the bare vehicle on flat ground, so the physics can be checked before the track is ported; the lap runs the whole car on the Test Pad | M | Files for a drop, launch, braking, steady corner and a full lap |
| [x] | **0.3** Check determinism: `record.ts --check` records everything again and compares | S | Files are identical. They are, also with scenarios run alone and with V8's optimiser or JIT off |
| [x] | **0.4** `core/jsmath`: V8's math code plus JavaScript's `hypot` and `round` | M | Zero differing bits on 200,000 inputs per function. Reached for all 21 functions, with no tolerance; the unit tests check it without Node |
| [x] | **0.5** Trace comparer, [`compare.ts`](tools/trace-recorder/README.md#comparing-two-traces): first step, field and size of a difference. In TypeScript, on the recorder's file code; the C++ side has to write the same format, from step 3.6 on | S | Finds a deliberate error in a copied trace, down to one bit |

### Milestone 1: the three libraries together

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [x] | **1.1** Qt window with a Vulkan swapchain, clear colour and resize | M | No validation messages on Wayland and X11 (through XWayland), synchronisation checks included: `--self-test` |
| [x] | **1.2** Triangle, depth, shader build, GPU timings | S | Timings printed: `--timings` |
| [x] | **1.3** QML over the 3D, with mouse and keyboard. **Decides decision 3** | M | A button works over a moving scene. It does: decision 3 stands. The interface gets each event first, the scene those it doesn't take |
| [x] | **1.4** SDL3 without video: list devices, show live axes in QML | S | G29 wheel and pedals move bars on screen. They do, tried by hand. Gamepads are read as well, all in SDL's one layout |
| [x] | **1.5** SDL3 audio stream playing a generated tone | S | No dropouts while resizing the window. None in 9 s of recorded output, through 100 window sizes with every core busy |
| [x] | **1.6** G29 constant force test, with a force limit and a stop key | M | The wheel pulls both ways; achievable update rate measured. It does, tried by hand: 500 forces a second handed to the driver, 2.2 ms apart at most |

### Milestone 2: see the car

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [x] | **2.1** GLB loader: meshopt, quantization, JPEG and PNG. WebP comes with the first content that uses it: the Bonneville doesn't | M | The Bonneville's 50 meshes and 37 materials load. They do, in 60 ms, and match what Three.js makes of the file; normals to within a rounding step |
| [x] | **2.2** Scene drawing: PBR materials, sun, sky colour, orbit camera | L | The car is recognisable beside a web screenshot. It is: with the web's live reflections, shadows and after-effects off, its average colour is within 2 of 255 from four sides, in about 1.2 ms of the graphics card. HDR, GT7 tone mapping, 4x edge smoothing and sky reflections came along from milestone 7 |
| [x] | **2.3** `track_data.json` and track geometry (`track-data.ts`). The samples' planned speeds come with step 3.9, the first to use them; the surface table with 3.4 and the pit lane with milestone 8 | M | Samples and projections match the web version. They do, to the last bit, on the flat Test Pad and on a made-up hilly, banked circuit |
| [x] | **2.4** Test Pad road mesh, kerbs and grass from track data. Also its barriers, boards, bridges and the haze; the asphalt's grain and rubbered line are left for milestone 7, the start lights for milestone 8 | M | The whole lap can be flown over. It can, and every triangle is the web version's |
| [x] | **2.5** Play a recorded trace: car, wheels, chase and cockpit cameras. Left for later: the body's fit to the physics' floor (11 mm higher on the Bonneville; done in step 3.5), the steering wheel's lock of other cars with step 4.2, the cameras' shake with milestone 4, blurred rims, flattened tyres and the driver's figure with milestone 7 | M | The car drives a lap nobody has ported physics for yet. It does, and the chase camera is the web version's to 1e-9 |

### Milestone 3: physics

Can run alongside milestone 2. Each step has its own trace or function test.

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [x] | **3.1** Vector, quaternion and matrix types with Three.js's order of operations (only what the physics uses) | S | Match on random inputs: 28 operations, 100,000 inputs each, to the last bit |
| [x] | **3.2** Tyres: brush and Magic Formula forces, slip, contact patch, load across the tread, water, wear, flat spots, and what heat does to grip. Left out: `ac-tyre.ts`'s own tyre, which only the LC26's old engine uses (the game keeps that to compare with). The flow of heat through the tyre is part of `VehiclePhysics` and comes with step 3.8 | M | Web output matches to the last bit: 48 functions, 100,000 inputs each, on 15 tyres. The curves of `docs/physics/*.csv` are older than the web version's present tyres, which miss them by up to 7 %, so the curves are compared with what its code gives now |
| [x] | **3.3** Suspension, strut, brakes, hydraulics, steering torque, aero frame; also how links give way and the slip that ABS and traction control aim for. Left out: the roll centre and the blended camber, scrub and trail, which only the LC26's old engine uses, and the `?ffbtrail=linear` switch. For later: the air behind other cars (`aero-wake.ts`) with milestone 8, and `mod-suspension.ts`, which turns a mod's numbers into a car's data, with the first car that needs it | M | Web output matches to the last bit: 25 functions, 100,000 inputs each, with the links, pads and power steering of 17 cars and 1,000 made-up suspensions |
| [x] | **3.4** Ground and wall queries (`TrackColliderQuery`) and the surface table (`track-surfaces.ts`): ground from a model's triangles, from a circuit's samples (what the Test Pad uses) and flat; barriers and how a car's outline meets them. Moved to milestone 6, as no circuit with a model is at hand to check it on: `track-colliders.ts`, which builds the pit road and its walls, and fitting a model's surfaces to its road. For step 3.6: the car's outline from its data (`body-outline.ts`) | L | Same hits as the web on random rays: 18 functions, 100,000 inputs each, to the last bit, on hundreds of made-up circuits and barriers, the Test Pad and the hilly circuit |
| [x] | **3.5** Car configuration types and the Scirocco, the Bonneville's base; then its `physics.json` patch, with the web's checks and messages. The Scirocco is a data file that `tools/export-car.ts` writes from the web version. Also the body's fit to the physics' floor, left from step 2.5. Refused with a message, as the physics to come don't have them yet: turbochargers, hybrid and electric drive, and moving wings (DRS). Left out of the types until their step: the garage's ranges (milestone 5), the planned speeds (3.9) and the computer drivers' values (milestone 8). Checking the whole of a `mod.json` is for milestone 6 | M | Loaded values equal the web's: every value of 88 cars, and the changed file or the list of problems for 971 files, to the last bit |
| [x] | **3.6** `VehiclePhysics`, part 1: body, springs, wheels at rest. Every recording runs the whole of a step, the settling one too, so `sim/vehicle` already has the tyres' forces, the air, the brakes, the engine with its automatic clutch, and the heat; parts 2 and 3 add what is missing and check the rest. Also the road's texture, hits on kerbs and the car's outline. Left out, as no car that can be loaded has them: turbochargers, hybrid and electric drive, moving wings. For milestone 8: the simpler physics of computer drivers' cars and the pit lane's driving on rails | L | Settling trace matches: some 450 values in each of 2,001 steps, to the last bit |
| [x] | **3.7** `VehiclePhysics`, part 2: tyre forces, drivetrain, brakes. Adds the gearbox (by itself, by the driver, and the driver's shifts over the automatic), the clutch pedal and stalling. The recordings use neither the pedal nor the driver's shifts, and not all of the automatic's rules: step 3.8's comparison covers them | L | Launch and braking traces match, and the corner's, to the last bit |
| [x] | **3.8** `VehiclePhysics`, part 3: heat, wear, damage, the rest. Adds barriers. `tools/vehicle-reference.ts` drives what the recordings leave out, on six of the web version's cars, two made-up ones and the Bonneville: barriers, wet roads, damage, the clutch pedal, hills, kerbs, concrete slabs and steps in a model's road. Those cars go without the parts that the native version refuses (see 3.5). Nothing in the program drives the car yet: that is milestone 4 | L | Full-lap trace matches, to the last bit over 44,333 steps, and so do 97 other drives |
| [x] | **3.9** `F12026CarSim`: a car with its driver on a circuit, in `sim/driven_car`: the player with ABS and traction control, the autopilot on its line, gears and clutch for both, lap and sector times, cuts and track limits, hill climbs, fuel, grid places, and being put back when lost or stuck. Also the track's planned speeds and the braking guide (`speed-profile.ts`). The LC26's aerodynamics come down to a short table there, so the table is carried and not the code behind it. `tools/export-car.ts` now adds to the car's file what the web version keeps in tables by a car's id: its starting fuel and measured limits. Left for later: steering with a stick or keys (4.1), the garage's setup (5), a circuit's model with its edges, kerbs and lanes, and the pit lane (6), and for milestone 8 flying and rolling starts, road cars' own lines, race plans and skills, the hold on the grid, the speed limiter, weather and judged track limits. Left out, as no car that can be loaded has them: ABS maps of endurance cars, the dial for slides and what hybrid cars and moving wings need. The program doesn't drive it yet | L | Test Pad lap trace matches. It does, with the autopilot itself driving, to the last bit in every one of its steps. So do 117 other drives, 28 made-up ways round for the timing and 48 braking guides |
| [x] | **3.10** Simulation thread and state hand-over, in `sim/drive_thread`: one step every 2 ms by the clock, making up for at most a quarter of a second, as in the web version. The newest state goes to the drawing thread without locks and is carried on to the moment of the picture. The car waits while no pictures are drawn. The program can now let the autopilot drive; the player's own controls come with 4.1 | M | One hour of simulated driving with no missed ticks or sanitizer reports. There were none: 1,800,002 steps in an hour by the clock, 7.2 ms late at most, and an hour each under the thread and address sanitizers at 5 and 3 times the pace |

### Milestone 4: first drive

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [x] | **4.1** Keyboard and gamepad driving (DualShock 4 at hand: left stick steers, right stick up is throttle and down is brake), with the web's steering filters, stick dead zone and curve. The steering assist is in the car (`sim/steering_assist`), the frame's keys and gamepad in `input/driving`: the keys' ramped pedals and their help past the tyres' grip, the stick's curve, gears on E and Q or ✕ and □, and the player taking the car back from the autopilot. "Drive it yourself" in the program, or `--player`. Left for later: choosing keys and buttons, the triggers as pedals and the sliders in a settings screen (5), the clutch on a key or button, mouse, touch, tilt and gyro steering, and keys by their place rather than their letter | M | The Bonneville laps the Test Pad. It does, driven by you with the DualShock 4 and with the keyboard, and by scripted drivers on the keys alone (88.0 s) and on a gamepad (84.2 s). The steering assist is the web version's to the last bit in 43 more drives and over 100,000 made-up steps |
| [x] | **4.2** G29: axis mapping, rotation range, paddles. The range is also what the steering wheel on the screen turns by, which the web keeps in a table for each car (`device-input.ts`), not in the car's file. `input/wheel`: the rim onto the car's lock, pedals through their calibration and the brake's curve, the rim's filter, with the web version's settings for a belt or gear base; `readWheel` reads the G29's axes and paddles (right gear up, left down, both neutral), and on Linux its driver's rotation from `range`. The clutch pedal counts once pressed past half way. Each car's lock is now in its file's `tables` (a mod has its base car's), and the steering wheel on the screen turns by it. Left for later: other wheels and pedal sets, calibration and button choices in a settings screen (5), a player's own lock for a car, the D-pad and other buttons, and pausing when the wheel is unplugged | M | A lap on the wheel. You drove one on the G29 and it works; a scripted driver on a made-up G29 laps the Bonneville in 84.0 s, and the wheel's maths is the web version's to the last bit over 100,000 frames |
| [x] | **4.3** Force feedback: `ffb-shaper` on the simulation thread. `sim/ffb_shaper` and `sim/ffb_toolbox`: the web version's shaper, with its curve, minimum force, damper, soft lock at the car's lock, downforce compensation, guard against a wall's knock, and the kerb, ABS, slide, rough ground and shift cues. Its settings are the web's for a belt or gear base. `sim/drive_force`: the car's figures for it after every 2 ms step, and the rim's angle between frames (`RimPath`, one reading late). `input/force_buzz`: the cues as buzzes on the real clock, as the web's own playback to a wheel. `DriveThread::setForce` shapes after each step. It lets go when paused (P or the panel's button), when frames stop coming, while the autopilot drives, and on exit. A car put back after its step gives the force of its settling, as in the web. Each car's rev lights (`revLightsRpm` in its file's `tables`) give the shift cue. The panel has a "Force feedback" button, and `--ffb` starts with it on. Left for later: its settings in a settings screen (5), wall hits once circuits have barriers (6), the web's kerb fallback by surface, the hardware damper, other wheels. With the car standing still, a centred wheel keeps pulling while the tyres stay twisted: the web's behaviour, kept | M | Feels right to you; zero force on pause, crash and exit. You tried it on the G29 and it feels right. The force after every step of 23 wheel drives is the web version's to the last bit, and so are 17 parts of the shaper over 100,000 inputs. On a pretend G29 the app sends 500 forces a second, and they end when the app is closed |
| [x] | **4.4** Engine loops, wind and tyre sound. A small Web Audio of our own, ported from Chromium 157 so that the web version's car sounds as it does in Chrome: `audio/param` (AudioParam time line), `nodes` (biquad, oscillator, buffer source), `sound_graph` (quanta of 128 frames, silence and tail times, gain), `compressor` (DynamicsCompressor), worked out on the sound thread without locks or allocation. `audio/car_sound` ports `CarAudioEngine` (synthesised voices, the bundled engine loops, sub, turbo and axle whine, tyre squeal and scrub, gravel, wind, compressor), `sound_bank` the engine loops of a car's own bank (`lc26-audio`), `sound_file` reads Ogg Vorbis (system libvorbisfile, optional) and WAV, `car_sound_player` plays it from the drive's state each 16 ms. The cockpit view sounds from inside, pause stops it. A mod car plays its bank (`modSoundOf`), others the web's loops, built in. The rest of a bank (turbo and gearbox whine with its live EQs, the one-shots, pops, backfires and rpm-sheet shots, skid, traction control, wind, tyres, bodywork, tone stages, the throttle-cut shift) followed: four made-up banks with every part (one on the web's defaults), and Chromium's own spread measured over six runs of each bank drive (`spread`). Not played, as for the web's player car: the engine heard from ahead, the driveline's and electric machine's loops; a granular bank plays its loops. Left for later: kerb roar and rumble, the stereo panner, HUD cues (10) | M | Pitch and load follow the car. 49 sound graphs and 11 car drives played as Chromium 157 plays them (filters and param time lines to the bit, the rest within 1e-6, or in a bank's drives within twice what Chromium itself varies by in that step: up to 3e-5, in a few tens of steps); Ogg and WAV, mono and stereo, decode as its decodeAudioData does. You heard the Bonneville's bank: like a V8 |
| [x] | **4.5** Basic HUD: speed, gear, revs, lap time, delta. The web version's default layout, Blade: `hud/blade` ports its choices (tones, tags, the delta's bar, the revs' bar and lights), `hud/hud_format` its `hud-format` (times, delta, speed in km/h or mph, gear, optimal and predicted lap), `sim/lap_delta` the `LapDeltaTracker` (trace every 10 m, best lap kept when 90 % filled, none on the out-lap), `sim/rev_range` the rev lights, `core/js_text` JavaScript's String(x) and toFixed (a tie rounds up). In the app `HudModel` and `qml/Hud.qml`: the bottom blade (speed, the gear tile with 8 + 8 rev lights, the delta, the revs where a car without ERS has them) and the lap timing top right, in the web's sizes, palette and fit to the screen, with its fonts. Left for later: tyres, fuel and electronics cells, the sector row, the other layouts, mph as a setting (4.6), the order, map and inputs widgets | M | Readable at speed. 14 functions over 100,000 inputs and drives of the delta tracker identical to the web's text and bits, and what the web's own Blade component shows (rendered with React in Node: texts, tones, lights, bars, glyphs) over 10,000 made-up cars and laps, line for line; side by side with the web game at 1280×720 the blade's parts sit in the same places, in the same faces and colours |
| [x] | **4.6** Pause, restart, quit, saved settings in the system's config folder. `content/player_settings` reads the web version's `bugesera.settings.v1` by its rules (`parsePlayerSettings`: the driving view, `wheel.ffbEnabled`, `ui.units.speed`) from `settings.json` in `QStandardPaths::AppConfigLocation`, and writes those three back, keeping the rest of the file (written aside, then renamed; an unreadable one moved to `.unreadable`). The app: Esc or the gamepad's Menu button pauses with the web's pause menu (Resume, Grid start; Quit for its Main menu), Backspace or View gives the web's grid start in practice (`resetRun` then `resetToStartGrid(false)`: a new run id, autopilot off, lap times kept), P the autopilot, H the HUD, Ctrl+Q quits; the view, force feedback and km/h or mph are kept. Left for later: the flying lap (the web's Backspace; needs the AI planner of milestone 8), the other views and settings as their parts come, the settings screen | S | Settings survive a restart. 4,000 made-up files (wrong kinds, misplaced and repeated keys, cut and broken texts) read as the web's `parsePlayerSettings` reads them; on Xvfb a run's view and unit change, quit from the menu and Ctrl+Q, are where they were in the next run; the self-test pauses and goes back to the grid |

**This is the first real checkpoint: a native sim you can drive.** Review the plan here before going wider.

### Packaging

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [x] | **P.1** Linux package: a Flatpak. `cmake --install` puts the program, the test car and circuit (`share/librecorsa-desktop/`, which the installed program reads from beside itself: `app/content_paths`), the desktop entry, AppStream data, icon and licences in place, under the app ID `io.github.escarneiro.LibreCorsaDesktop`. `packaging/flatpak/` builds on the KDE runtime 6.11 with SDL 3.4.20 (the version wheels, gamepads and force feedback were checked with; the runtime has 3.2), meshoptimizer, nlohmann/json and stb from pinned commits, and this repository as committed. A package has no recorded lap, so the panel has no button for one. Left for later: building it in CI and offering the bundle on GitHub Releases, Flathub, an RPM | M | It installs and drives. It does: the self-test passes in the Flatpak on the RX 6600 (the system's validation layer lent to it), 0 validation messages and 0 sound gaps; built with the SDK's GCC 15, every test passes, once the car-sound test's Bonneville drives played its manifest with made-up files: libvorbis builds with `-ffast-math`, so each build of it decodes a little differently (within 2e-7 of Chromium's FFmpeg), and those drives, near the compressor's knee, turned that into up to 3e-5. Decoding Ogg is checked apart, against `decodeAudioData`; the desktop entry and AppStream data pass their validators |
| [ ] | **P.2** Built in CI on every tag, the bundle on GitHub Releases; then Flathub | S | A player installs it from the release page |
| [ ] | **P.3** Windows and macOS builds in CI, so portability doesn't rot | M | Both build and pass the tests |

### Milestone 5: game shell

The web version's menus in QML, over the live scene, from `docs/DESIGN.md` and `src/components/`.

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [x] | **5.1** Design tokens and parts: colours (and the colour-blind palettes), type roles, radii, sheet, card and well, with the scene blurred behind the glass; Button, SettingRow, Toggle, Slider, Stepper, Segmented, Select, Tabs, NavList, MediaTile, badges, key caps and pad glyphs, the prompt bar, icons. `--kit` shows them all, as the web's `/kit`. Part 1 done: tokens, fonts, type roles laid out as CSS does, glass (`render/glass`, the overlay laid on in sRGB values as a browser does), Sheet, Card, Well, Meter, Button, IconButton, the lucide icons; the kit's type roles, buttons and surfaces within 2.6 to 4.6 of 255 of the web's pictures, mean colours within 0.5. Part 2 done: SettingRow, Toggle, Slider, Stepper, Segmented, Select (its list a popup), OptionTile, TextField, every icon of the web's registry; the kit's setting rows, choices and text fields within 2.9 to 3.9 of 255 of the web's pictures. Part 3 done: Tabs, NavList, MediaTile, Badge and StatusDot, KeyCap with drawn arrows, PadGlyph (Xbox, PlayStation and any other pad), PromptBar; tabs and lists 3.3, badges 5.1, prompts 5.7, choices with its media tiles 3.9 of 255 from the web's pictures. Tile edges are drawn in whole device pixels, as Chromium draws a 1.5 px border | L | The kit beside the web's `/kit` in pictures: same sizes, faces and colours |
| [x] | **5.2** Focus and navigation (§7): one focus for mouse, keys and gamepad, back one level, tabs on LB / RB (Q / E), prompts for the input last used. Part 1 done: `app/focus_nav` (`FocusNav` on a screen, the `Nav` marks, the `Navigation` singleton with the input used last), `input/menu_pad` (a pad's or a wheel's menu buttons, repeats after 360 ms then every 110 ms, the pad's family, the search for the nearest part, which matches the web's over 100,000 made-up screens); the parts hand on what they don't use at their ends, tabs and lists aren't focused by hovering, a row's reset button is passed by the arrows; the kit page driven by keys, a pretend Xbox 360 pad and the mouse. Part 2: the kit's settings screen (`kit/KitSettings`: categories, tabs on Q / E or LB / RB, back to the categories, Simple / Advanced, cards with their reset, a greyed-out row) and the parts it needed, `ui/Disclosure`, `ui/ConfirmDialog` (its own navigation while open; a popup keeps every key that bubbles up to it, so it hands them on with `FocusNav.takeKey`), `ui/Toast` and `ToastRegion`; `FocusNav.moveHandler`, `partsAbove`, a zone that is one part, `Navigation.focusFirst`. Driven by keys, a pretend pad and the mouse. Qt writes QML's messages to the journal unless `QT_FORCE_STDERR_LOGGING=1` is set |
| [x] | **5.3** Title menu over the live scene, its rail with what the port has (Drive, Circuit, Car, Settings, Credits); Drive to the car, Quit from the pause menu back to it. The test panel moves behind `--dev`. Part 1 done: `Title.qml` (the logo from `tools/export-logo.ts`, the rail with Drive, Circuit, Garage, Settings, Credits and Quit, "up next" with the circuit's outline, footer prompts and links), `ui/RailRow`, `ui/HeroAction`, `ui/Logo`, `ui/TrackOutline`; `sim/title_camera` (the web's showroom camera at its title angle) and a lens shift (`Camera::shiftX`, the sky too) to frame the car right of the rail; `app/title_content` (the circuit's name, city, length, turns and outline, the car's title, class, livery from its mod.json: `modCarOf`); `SceneControls` `title`, `drive`, `toTitle`, `frameTitle`; Main menu in the pause menu; `--dev`. The game now takes a frame's pad reading before the menus act on it, and gear buttons held as the car starts or resumes change no gear (`DrivingControls::holdAsBefore`). Part 2: the panels beside a slim rail (`qml/title/`: `PanelFrame`, Circuit and Garage with what Drive uses, Settings with the view, the unit and force feedback, Credits with this version's own), the cursor kept on the rail entry, Esc / B back to it then closed, Q / E and LB / RB through the panels; below 1024 px the panel takes the width and the cursor goes into it. `Button.padPrompt` (a pad glyph in pad mode), `SceneControls` `seat` writable and `canCockpit` | M | Title, drive, pause, title on all three inputs; beside the web's title screen in pictures |
| [x] | **5.4** Settings: Driving, Controls, Display, Audio, Profile, with the settings the port has, by the `bugesera.settings.v1` rules. Display also has the desktop's own Window mode, Windowed or Fullscreen (the web leaves that to the browser): F11 or Alt+Enter switch it anywhere, in the menus and while driving; the program starts as it was left, `--fullscreen` and `--windowed` override it for one run; kept in a key of the port's own that the web's rules leave alone. Fullscreen covers the screen the window is on. Part 1 done: `content/player_settings` keeps every field the port can honour (aid preset, gamepad steering assist, gearbox, clutch, the keys' and pad's tuning with the steering assist's sliders, the wheel's type, rotation, pedals and force, volume, mute, kerbs' level for later, the speed's unit), one list of fields for reading and writing; the web's `padSensitivity` where a file has no `padTuning`; numbers past a double's range read as JSON.parse ends up with them; 2,500 made-up files read field for field as the web's `parsePlayerSettings` reads them. `input/driving_settings` turns them into the drive's tunings (the web's defaults are the drive's own; a Logitech base the player gave no type takes the belt driven wheel's dead zone, filter, rotation and minimum force); `SceneControls::changeSettings` applies each while driving (`DriveThread::setForceSettings`, `CarSound::setVolume`) and saves them. Part 2 done: `app/qml/settings/SettingsScreen.qml`, the web's `SettingsScreen` (categories, tabs, cards, Simple / Advanced kept as `ui.detail`, row and card resets, B steps back a level), from the title rail's Settings (the Settings panel is gone, as the web's rail opens the screen) and the pause menu's new Settings; its rows are the web's own definitions, written by `tools/export-settings-rows.ts` to `settings/rows.js`, with the settings the port has (Driving, Controls, Force feedback, Display, Audio; Profile left out: the port keeps no profile yet); `settingFields` / `setSettingField` reach each field by the web's name. A wheel with no type chosen shows, and is judged changed against, what its base fills in. Part 3 done: `RenderWindow` `showAsKept`, `switchWindowMode` (F11, Alt+Enter, caught before the interface), follows the setting (Display › Interface › Window mode) and keeps the desktop's own fullscreen control; a window started fullscreen gets its own size centred on its first time windowed; `--fullscreen` / `--windowed` for one run; `desktop.windowMode` in the file. Self-test switches both ways on Wayland and X11; kept between runs, the override, the setting and the window manager's request checked on Xvfb under icewm | M | Settings files read and written as the web's (fuzzed as in 4.6); each change takes effect while driving; the window mode switches both ways by the setting, F11 and Alt+Enter, and is kept between runs, on Wayland and X11 |
| [x] | **5.5** Car and circuit browsers (`ContentBrowser`): search, filters with counts, sort, grid, favourites and recents, over the built-in content and a folder of one's own mods. Part 1 done: `content/mod_manifest` (the web's `validateModManifest`, every problem in its words; 3,500 made-up manifests), `content/game_content` (packages found in folders of mods, by their `_index.json` or as found, and in the built-in content with the Test Pad; checked as mod-loader.ts reads them; cars and circuits as the registries list them, venues as `groupVenues` groups them; a car on a model the port hasn't is listed, not drivable), `content/content_browser` (ContentBrowser's search, picks, counts, sorts, groups and selection; CarBrowser's and CircuitBrowser's groups, sorts, search texts and facts lines, in English), `content/locale_text` (ICU: the search's folding, `localeCompare`), favourites and recents in `PlayerSettings::library` (the web's `parseLibrary`, `toggleLibraryFavorite`, `pushLibraryRecent`; a mod's ids kept, which the web's reader drops). `tools/content-browser-reference.ts` runs the web's loader functions and the browsers' own code, cut out of their `.tsx` files, over made-up packages and 600 browser states. Part 2 done: `app/loaded_scene` (`loadCar`, `loadTrackScene`: model, physics, sound bank, scenery, off the window's thread), `RenderWindow` loads a choice (`SceneControls::chooseCar`, `chooseCircuit`, `loadAsked`) with `std::async` and swaps it in between frames (`Renderer::setModels` uploads first, then waits for the card; `SceneControls::setContent` stops the car, parks the new one, its HUD, sound, recording only for the car and circuit it was made with), a second choice made meanwhile follows; the choice kept in `desktop.car` / `desktop.track` and the recents (`pushLibraryRecent`), started with by the web's rules (`startCar`, `startTrack`); `--car` and `--track` take ids or files, `--mods FOLDER`, the player's `mods` folder and, from the repository, `public/mods`; the title screen names the listed layout and quality; the test panel's "— next" buttons; self-test swaps both while driving and back (its own package of copies). Part 3 done: `app/browser_model` (a `BrowserModel` per browser on `SceneControls`: filter lists with counts, the wall's groups and runs, cards, the detail, the main action and its state, favourites kept, layouts per venue, circuits' outlines on a thread), `title/ContentBrowser.qml` (filter bar, wall, detail pane, footer, the web's keys and pad buttons; `LayoutChoice` as a segmented row for two layouts, a list for more); Circuit is the circuit browser, Garage's Change car opens the car browser and comes back after a choice; FocusNav's `secondary` (X), MediaTile's media, action and two-line titles; the self-test picks a layout, stars, and loads through the browsers. Liveries are listed, not chosen (milestone 6) | M | Lists, filters and sorts as the web's over the same items; choosing one loads it |
| [ ] | **5.6** Garage: the setup screen and the garage's ranges, left out of the car data in 3.5. Part 1 done: the setup and what it does to the car. `sim/setup_data.hpp` (`ChassisSetup` with the web's 46 offsets, `TyreSetup`, the tuner's dials, the sheet's rows and groups, `GarageData`), `sim/car_setup` (`CHASSIS_LIMITS`, `clampChassisSetup`, the starting fuel, `withChassis`: springs, bars (detached where the car allows it), bump stops, packers, third springs, dampers, brakes, the differential's preload, aero heights), `sim/setup_sheet` (the web's GT3 sheet: each row's value, a change to it, clamping a state to the sheet), `DrivenCar::setChassis`, `setTyres`, `tyres` (`applyChassisSetup`, `setTyreSetup`, `getTyreSetup`: refuel, blankets, toe, engine braking, ducts, steering ratio through `Vehicle::lock`, ride height, pressures stated at a reference temperature), `content/garage_file` (`loadChassisSetup` and `loadTyreSetup` with their writers; `GarageFile` keeps them under the web's own keys, one per car model; a mod's is its base's: `CarData::model`). The car files carry the garage's tables (`tables.garage` from `tools/garage-tables.ts`: fuel, steering ratio, wing steps, the sheet with its English texts), the profile's pressure and camber ranges, `setupPressureRefC` and `allowNoArb`. The kept setup goes on the car as it starts (`SceneControls::putSetupOn`, `garage.json` beside `settings.json`). `tools/setup-reference.ts`: 1,300 saved setups, 250 sheet states and 150 cars changed three times each (the Scirocco, the Bonneville and a made-up car with its own ranges, bars that come off, wishbones and third springs on both axles) give the web's car to the last bit in 56 readings; 21 new drives (setups changed before and while driving, by keys, stick and autopilot) in the driven-car reference. Not ported: wing steps (the Scirocco has none), gear sets and cooling, a car's `staticToeDeg` (no car has one), `rebaseSavedFuel` (two hosted cars only). Part 2 done: the Garage screen (the web's EngineersGarage) in the title screen's Garage panel and as the pause menu's new Garage (`qml/garage/`: `GarageSheet` with the car, the saved setups and the sheet's pages, `GarageScreen` over the paused car; `app/garage_model`: rows, values and texts, changed counts, Reset row / page / all, the note with Undo), the setups saved by name (`lc.garage.presets.<model>`: `readGaragePresets`, `garagePresetsText`, loading one onto the car through the sheet, "Setup N", a full list of 24), the electronics' dials (`DrivenCar::setTuner`, `tuner`: TC, TC cut, ABS, brake bias and migration, engine map, as `setLiveTuner` and `getLiveTunerState` set and read them) and the player's own TC and ABS levels kept per car and assist preset (player-aids.ts: `lc.garage.aids.<model>`, dropped when the preset is chosen again), the rows' texts as the web formats them (`rowText`, the texts in the car files; pressures in bar or psi by `ui.units.pressure`), the screen's English words from `menu.garage` (`tools/export-garage-texts.ts`). 400 lists of saved setups read, written and loaded, 400 files of aid levels kept and dropped, every sheet text, and a drive with the dials changed between stops, as the web's. Not ported: share codes, import and export, the Tyres and brakes now card (part 3); factory setups (none for the Scirocco), a compound or aero package to choose (one each), a livery to choose (milestone 6), the pause menu's own car browser (the title screen's only), `absAllowed`, slip-angle TC, the differential and hybrid dials (no car has them). Part 3: share codes (`setup-share.ts`: copy, paste, a file in and out) and the Tyres and brakes now card (`TyreBrakeGrid`) | M | A changed setup gives the web's car data to the last bit |
| [ ] | **5.7** Track map in the HUD: the Blade's map (`BladeMap` in `BladeOrder.tsx`, on `buildHudMap`, `mapPoint` and `mapHeading` of `hud-style-parts.tsx`), the circuit's outline with the start line and the car placed by its lap fraction; the whole lap (up to 300 × 236 px) or the zoomed heading-up map around the car (360 m round, 204 px), as the `hud.mapMode` setting says (a row in the Settings screen's HUD category), top left where the web has it, under the order window (the order window itself, its positions and gaps, comes with racing in milestone 8, as do the other cars' dots) | M | The map's points, heading and car place identical to the web's over the Test Pad and made-up circuits; side by side with the web game, the map sits in the same place, in the same size and colours, in both modes |
| [ ] | **5.8** Translations: the 13 languages, read from the web's own `src/i18n/messages` | M | Every text has its key; the language changes live |

### Later milestones

Split into steps of the same size when we reach them.

| Milestone | Contents | Needs |
| :-- | :-- | :-- |
| **6. Real content** | Mod packages, GLB circuits with colliders (reading them into `GroundLayer` and `Walls`, fitting their surfaces to the road, `drawn-surfaces.ts`, drawn barriers, and the pit road of `track-colliders.ts`), KTX2, other cars one config at a time, liveries. With the cars that need them, the garage's parts left out of step 5.6: wing trim steps (`wingClickDeg`; the Scirocco's are 0), gear sets and radiator / cooling steps, a car's own `staticToeDeg` added to the toe offsets, `rebaseSavedFuel` (a saved fuel load moved onto a new tank, AMG GT3 and LMDH only), and bars that come off in a sheet (`allowNoArb`; carried and tested, no exported car has it) | 4 |
| **7. Graphics** | Shadows, live reflections of the surroundings, glare, paint flake and glass at grazing angles, time of day, physical sky, rain, night, particles, mirrors, clouds last | 2, 6 |
| **8. Racing** | AI drivers, start, flags, penalties, pit stops, weather, qualifying, results | 4, 6 |
| **9. Laps and replay** | Ghosts, telemetry analysis, replay, TV cameras, career, UDP telemetry | 8 |
| **10. Full sound** | Layered banks, other cars in 3D, contact noise, spotter, music | 4 |
| **11. Online** | Protocol 5 wire format, rooms over WebRTC, boards, accounts | 8, constraint 4 |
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
| HUD scope: 15 layouts | Port one well, then go by use |

## 9. How we work

1. One step at a time, in order within a milestone. Say "do step 0.1" to start.
2. Read the TypeScript for that step first, including its header comment and its `verify-*.ts` suite.
3. Port behaviour before improving it. Fixes that change results go in separate commits.
4. A step is done when its check passes and has been run, not when the code compiles.
5. Record decisions and surprises in this file.
