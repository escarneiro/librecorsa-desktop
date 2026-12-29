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
| [x] | **2.5** Play a recorded trace: car, wheels, chase and cockpit cameras. Left for later: the body's fit to the physics' floor (11 mm higher on the Bonneville; done in step 3.5), the steering wheel's lock of other cars with step 4.2, the cameras' shake with milestone 4, blurred rims, flattened tyres and the driver's figure with milestone 7 (a converted car's own driver came early: `content/car_driver`, with skinned meshes; the stand-in figure for cars without one is still for then) | M | The car drives a lap nobody has ported physics for yet. It does, and the chase camera is the web version's to 1e-9 |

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
| [x] | **3.9** `F12026CarSim`: a car with its driver on a circuit, in `sim/driven_car`: the player with ABS and traction control, the autopilot on its line, gears and clutch for both, lap and sector times, cuts and track limits, hill climbs, fuel, grid places, and being put back when lost or stuck. Also the track's planned speeds and the braking guide (`speed-profile.ts`). The LC26's aerodynamics come down to a short table there, so the table is carried and not the code behind it. `tools/export-car.ts` now adds to the car's file what the web version keeps in tables by a car's id: its starting fuel and measured limits. Left for later: steering with a stick or keys (4.1), the garage's setup (5), a circuit's model with its edges, kerbs and lanes, and the pit lane (6), and for milestone 8 flying (since done, in 8.5) and rolling starts, road cars' own lines, race plans and skills, the hold on the grid, the speed limiter, weather and judged track limits. Left out, as no car that can be loaded has them: ABS maps of endurance cars, the dial for slides and what hybrid cars and moving wings need. The program doesn't drive it yet | L | Test Pad lap trace matches. It does, with the autopilot itself driving, to the last bit in every one of its steps. So do 117 other drives, 28 made-up ways round for the timing and 48 braking guides |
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
| [x] | **P.1b** An AppImage for the releases (`packaging/appimage/`), built in Docker on AlmaLinux 9 with Qt 6.12.1; the first is `native-0.1.0`. Built by hand for now: P.2 moves it to CI | S | It starts on a system without Qt |
| [x] | **P.1c** A zip for Windows (`packaging/windows/`), cross-compiled in Docker with MinGW-w64 and tried in Wine only: wheels, gamepads, sound and Direct Input force feedback on a real Windows are left | M | It drives in Wine; the suites pass there but for the last digit of Windows' `pow` |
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
| [x] | **5.6** Garage: the setup screen and the garage's ranges, left out of the car data in 3.5. Part 1 done: the setup and what it does to the car. `sim/setup_data.hpp` (`ChassisSetup` with the web's 46 offsets, `TyreSetup`, the tuner's dials, the sheet's rows and groups, `GarageData`), `sim/car_setup` (`CHASSIS_LIMITS`, `clampChassisSetup`, the starting fuel, `withChassis`: springs, bars (detached where the car allows it), bump stops, packers, third springs, dampers, brakes, the differential's preload, aero heights), `sim/setup_sheet` (the web's GT3 sheet: each row's value, a change to it, clamping a state to the sheet), `DrivenCar::setChassis`, `setTyres`, `tyres` (`applyChassisSetup`, `setTyreSetup`, `getTyreSetup`: refuel, blankets, toe, engine braking, ducts, steering ratio through `Vehicle::lock`, ride height, pressures stated at a reference temperature), `content/garage_file` (`loadChassisSetup` and `loadTyreSetup` with their writers; `GarageFile` keeps them under the web's own keys, one per car model; a mod's is its base's: `CarData::model`). The car files carry the garage's tables (`tables.garage` from `tools/garage-tables.ts`: fuel, steering ratio, wing steps, the sheet with its English texts), the profile's pressure and camber ranges, `setupPressureRefC` and `allowNoArb`. The kept setup goes on the car as it starts (`SceneControls::putSetupOn`, `garage.json` beside `settings.json`). `tools/setup-reference.ts`: 1,300 saved setups, 250 sheet states and 150 cars changed three times each (the Scirocco, the Bonneville and a made-up car with its own ranges, bars that come off, wishbones and third springs on both axles) give the web's car to the last bit in 56 readings; 21 new drives (setups changed before and while driving, by keys, stick and autopilot) in the driven-car reference. Not ported: wing steps (the Scirocco has none), gear sets and cooling, a car's `staticToeDeg` (no car has one), `rebaseSavedFuel` (two hosted cars only). Part 2 done: the Garage screen (the web's EngineersGarage) in the title screen's Garage panel and as the pause menu's new Garage (`qml/garage/`: `GarageSheet` with the car, the saved setups and the sheet's pages, `GarageScreen` over the paused car; `app/garage_model`: rows, values and texts, changed counts, Reset row / page / all, the note with Undo), the setups saved by name (`lc.garage.presets.<model>`: `readGaragePresets`, `garagePresetsText`, loading one onto the car through the sheet, "Setup N", a full list of 24), the electronics' dials (`DrivenCar::setTuner`, `tuner`: TC, TC cut, ABS, brake bias and migration, engine map, as `setLiveTuner` and `getLiveTunerState` set and read them) and the player's own TC and ABS levels kept per car and assist preset (player-aids.ts: `lc.garage.aids.<model>`, dropped when the preset is chosen again), the rows' texts as the web formats them (`rowText`, the texts in the car files; pressures in bar or psi by `ui.units.pressure`), the screen's English words from `menu.garage` (`tools/export-garage-texts.ts`). 400 lists of saved setups read, written and loaded, 400 files of aid levels kept and dropped, every sheet text, and a drive with the dials changed between stops, as the web's. Not ported: share codes, import and export, the Tyres and brakes now card (part 3); factory setups (none for the Scirocco), a compound or aero package to choose (one each), a livery to choose (milestone 6), the pause menu's own car browser (the title screen's only), `absAllowed`, slip-angle TC, the differential and hybrid dials (no car has them). Part 3 done: share codes (`content/setup_share`: the web's `setup-share.ts` with its own JSON reader and writer over UTF-16, so that keys given twice, lone surrogates, a BOM and odd numbers go as in a browser; `content/setup-share-cars.json` from `tools/export-share-sheets.ts` has every web car's name, sheet and first compound, for a code made for another car), Share code to the clipboard (the setup as it stands, or a saved one), Import of a pasted code or JSON with what it holds and Apply or Save & apply (a full list and a name taken as the web), Export to `setup-<car>-<name>.json` in the Downloads folder; the browser's file picker is the port's own list of the `.json` files in the Downloads, Documents and Desktop folders (the Flatpak can read and write Downloads), and the Tyres and brakes now card on a page with `liveTyres` while a car is out (`hud/tyre_card`, the web's `TyreBrakeGrid`, from `DriveState::tyres` as F12026CarSim's telemetry rounds them; °C or °F by `ui.units.temperature`, now a setting). `tools/share-reference.ts`: 3,000 inputs decoded (codes, JSON, wrapped, damaged, long, keys given twice, lone surrogates, bad UTF-8), 600 setups built and 600 put on other cars, as the web's; `tools/tyre-card-reference.ts`: 1,000 cards rendered by the web's own component with React and every part read back out, and 3,000 values in each unit, the same. Found on the way: the presets saved compound "medium" (now the car's own, as the web's), and the exported sheets' `perUnit` lost its exact fraction. Not ported: the card's tooltips, and the card on the title screen (the web shows its idle telemetry there; here the card waits for a car out) | M | A changed setup gives the web's car data to the last bit |
| [x] | **5.7** Track map in the HUD: the Blade's map (`BladeMap` in `BladeOrder.tsx`, on `buildHudMap`, `mapPoint` and `mapHeading` of `hud-style-parts.tsx`), the circuit's outline with the start line and the car placed by its lap fraction; the whole lap (up to 300 × 236 px) or the zoomed heading-up map around the car (360 m round, 204 px), as the `hud.mapMode` setting says (a row in the Settings screen's HUD category), top left where the web has it, under the order window (the order window itself, its positions and gaps, comes with racing in milestone 8, as do the other cars' dots). Done: `hud/hud_map` (`buildHudMap` over the track as the game drives it, `mapPoint`, `mapHeading`, and `bladeMap`, the Blade map's box, scale, turn, start line and strokes), drawn in `Hud.qml` as the web's SVG draws it (the zoomed map turned about the car and cut to its circle; the strokes drawn at 4 times the size and shrunk, as Qt's multisampled layers trip Vulkan's synchronisation checks when redrawn every frame), `hud.mapMode` kept in `settings.json` with its row in a new HUD tab of Settings › Display (Advanced, as the web's), and the order window's header over it as the web shows it in practice: the session, the lap ("Out lap", a hill climb's "Run"), and the Invalid chip. `tools/hud-map-reference.ts`: the Test Pad, the hilly circuit, three turned or mirrored copies and a point-to-point course, 600 places and 300 maps each rendered by the web's own `BladeMap` with React, every attribute equal. The header's footer (the weather and the track limits) waits for the weather and the circuits' limits; its room is kept, so the map is where the web's is | M | The map's points, heading and car place identical to the web's over the Test Pad and made-up circuits; side by side with the web game, the map sits in the same place, in the same size and colours, in both modes |
| [-] | **5.8** Translations: the 13 languages, read from the web's own `src/i18n/messages`. Skipped for now at the user's wish (2026-12-21); the port is in English | M | Every text has its key; the language changes live |

### Milestone 6: real content

Circuits as their own models, with the ground, surfaces and walls the web drives on, then cars' liveries and other
textures, their cameras, lamps and instruments. Committed tests use made-up models only; the imported circuits and cars in `public/mods` are tried locally.

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [x] | **6.1** A circuit's own model in the scene: WebP textures (`EXT_texture_webp`, system libwebp), the circuit's GLB (`metadata.mesh.url`, a .glb of its own package) made ready as `scene-builder.ts` makes it (`content/circuit_model`: colliders and hidden nodes, cut materials and scenery boxes, the old kerbs, the scan materials' cleaning with `alphaKind` read as Chromium reads it, the rough-diffuse copy, decals and `depthOffset` as depth bias, draw order and depth writes), drawn in place of the road made from the samples; circuits without a model, or whose model can't be read, keep that one. Left for milestone 7: shadows, the asphalt's sheen, wetness, surface, leaf and tree detail, alpha to coverage, wires, water, the rough diffuse itself, `KHR_materials_unlit` drawn unlit. Left for 6.2: `fitVisualRoad`, `fillRoadSeams`. Venue files split by layout (`venue-model.ts`) only serve hosted circuits: left out | M | On made-up circuit models, the nodes, meshes and materials kept as Three.js and the scene builder keep them; side by side with the web game on a local circuit, the same scene |
| [x] | **6.2** Ground from the model: `TrackColliderQuery.fromTrackRoot` (the road collider and the surface meshes into `GroundLayer`s, by the circuit's surface table), the surfaces fitted to the road (`conformSurfaces`) and the scene's road with them (`fit-visual-road.ts`). Part 1 done: `content/three_tree` (the objects, names, userData and world matrices Three.js's loader makes of a model; a node's matrix taken apart and put together as Three.js does, `recomposed`) and `content/circuit_ground` (`modelGroundLayers`: the layers as `fromTrackRoot` reads them before fitting). Part 2 done: the fitting (`conformTrackSurfaceColliders`, `clearOffroadOverRoad`) in `modelGroundLayers(model, fitted)`, and the cars on it (`LoadedTrack::ground`, built before the model is made ready; `DrivenCar` and `DriveThread` take a `Ground*`; the track limits judged on it). Part 3 done: the autopilot's edges from the model (`sim/autopilot_edges`; `OwnLine` keeps inside them) and the drawn road laid on the fitted ground (`content/visual_road`, `fitVisualRoad`: the asphalt on the ground, the rest carried with it; Three.js's shared geometry, `MeshPart::geometry`, and quantized positions written back as it rounds them). Its `onGround` tag only takes shadows away: milestone 7. `kerbLimits`, the kerbs' widening of the lateral range (`lateralRangeAt`, `ownRangeAt`) and flying starts (`startPose` with the collider) serve no car or session the port has yet: milestone 8. Part 4 done: the road's seams filled (`content/seam_fill`, `fillRoadSeams`: strips under the asphalt's outer edges along the lap, where the surface beside them doesn't meet them, drawn as that surface; `MeshPart` keeps how normals and picture places are stored, and the `_DRIFT` mark). The drawn surfaces' rules (`drawn-surfaces.ts`) are only for hosted circuits (mods' ids start with "mod:"): left out. The pit lane's colliders: 6.4 | L | Ground hits on made-up circuit models identical to the web's; drives on them identical |
| [x] | **6.3** Walls from the model: `TrackWallQuery.fromTrackRoot` (the wall colliders, the circuit's `barrierMeshes`, `roadFacing`), drawn barriers; the cars and force feedback meet them (the wall cues of step 4.3 become reachable). Done: `sim/walls` reads triangles with the drawn barriers' rules (`WallTriangle`, `RoadFacing`, `WallFilter`), `content/circuit_walls` (`wallTriangles`, `facesRoad`, `circuitWalls`), `sim/pit_lane` (`PitLane::build`, the web's `PitLaneModel.build`, and `pitLaneWallFilter`, its `pitLaneWallExcluder`; `TrackData::pitLane`, `pitBoxes`), `LoadedTrack::walls` read before the drawn road is fitted, `DrivenCar` and `DriveThread` take them and the car meets them only on a model's ground (as `attachColliders`). The hosted circuits' tables (`PIT_LIMIT_LINES`, `PIT_BOX_STRIP_OVERRIDES`) are left out, as those circuits can't be loaded. The pit road's walls, and the walls no one sees, are 6.4 | M | Wall queries and drives into walls on made-up models identical to the web's |
| [x] | **6.4** The pit road of `track-colliders.ts`: the pit lane's ground, its road and edge walls, the walls no one sees from it (driving the pit lane itself comes with racing, milestone 8). Done: `content/pit_road` (`pitRoadOf`: `buildPitRoad` from the drawn pit asphalt, `buildPitLaneGround`'s bridge over the pit ground's holes and walls at its drop-offs, `invisiblePitWalls`; `circuitColliders` is `trackColliders`: the walls with the edge walls and without the unseen ones, the ground with the bridge and pit road in it). `loadTrackScene` builds both through it before the drawn road is fitted, so the road is laid on the pit road's ground too | M | Ground and walls of made-up circuits with a pit lane identical to the web's |
| [x] | **6.5** Liveries: a mod car's skins (the manifest's `skins`, the textures each replaces), chosen and kept per car as the web's livery picker does. `content/car_livery`: which livery a car wears (the one kept, else its first, the model's own paint), its folder and picture; the materials it repaints (the model's `skinMaps`, by the materials' names) and the parts of the model it shows (`partVariants`); its files read, each once. `ModelView::setPaint` swaps only those colour textures, so a livery goes on without loading the car again, while driving too; it is read off the window's thread. Kept in `desktop.carSkins` (the web's `librecorsa.carSkins`). `title/LiveryPicker.qml` (the web's CarSkinPicker) in the Garage and the car browser: pointing or focusing previews the picture and name, a click, Enter or A puts it on; the pictures and the title screen follow. `tools/livery-reference.ts` runs the web's `carSkin`, `portedSkinFor`, `collectSkinSlots` and `applySkin` over made-up packages, 60 made-up models with 6 liveries each, and 400 saved choices. Not copied: a file that can't be read leaves the model's own paint, where the web leaves what the last livery put there. Not ported: painted-atlas and procedural liveries (the game's own cars), `.ktx2` files (step 6.6) | M | The same textures on the car as the web's for each skin; the choice kept |
| [x] | **6.6** KTX2 textures (`KHR_texture_basisu`) for models that carry them, decoded as the web's transcoder does. `content/ktx2` (Basis Universal 1.50's transcoder, the version Three.js ships, vendored in `third_party/basisu`): ETC1S to BC1 or BC3, UASTC to BC7, plain pixels where the sizes don't fit blocks, the web's rule for desktops (`render/ktx2.ts`); kept packed on the card with the file's own smaller copies (`Image::packing`, `Ktx2Extras`, `TextureImage`); a texture's KTX2 picture before its WebP one; liveries too, which the web can't read. `tools/ktx2-reference.ts` runs the web's own loader in Node over 12 pictures (and 300 by chance, not kept). Not read, as the format's glTF extension doesn't allow them: cubes, piles, HDR, and pictures already in a card's format | S | Decoded images equal to the web's |
| [x] | **6.7** Other cars, one config at a time, as content allows (see Open Questions in the content evaluation): mods on bases other than the Scirocco, each with what its physics needs; with them the garage's parts left out of step 5.6 (wing trim steps, gear sets and cooling, `staticToeDeg`, `rebaseSavedFuel`, bars that come off in a sheet). Asked for first (local mods marked "Can't be driven yet": the Skyline R33 JGTC and Audi TT-R ABT on `nissan-r33-jgtc`, the GT-R Nismo on `nissan-r32-jtcc`). Part 1 done, the R33 (`content/cars/nissan-r33-jgtc.json`, from `NISSAN_R33_SIM_PROFILE` by `tools/export-car.ts`): turbochargers with their anti-lag and the torque's response, aero by ride height (`AeroMap`: its delays, its roll and yaw terms), the floor plank, wing lift by yaw, the downshift's over-rev guard, power steering fading with speed, rocker progressivity, traction control's rear-slide rule, pressures stated at the sheet's own temperature, its five race compounds (`DrivenCar::fitCompound`) and three aero packages (`turnWings`, `packageEffect`). `kOwnCars` in `content/car_file` lists the cars; the patcher takes a turbo and checks a map's shape as the web does. The Garage chooses the compound and the package, saved setups and share codes carry them, and the engine's sound gets the boost. A sound bank's loop at 0 rpm is taken when it brings its own speeds. Checked: vehicle, setup, car and drive references with the R33 (and made-up cars on it) bit for bit; the local Audi and Skyline mods too, by hand (`CAR=<glb>` of `driven-car-reference.ts`, `LCD_DRIVEN_CAR_REFERENCE`). Left out: the boost gauge of the web's GT clusters, the compound's colour on the drawn tyres, wing trim steps, gear sets and cooling, `staticToeDeg`, `rebaseSavedFuel`, bars that come off. Not as the web: once a compound is changed, the sheet shows the pressures the car has (the web's sheet keeps the old ones), and pressures the player set stay as set. Part 2 done, the R32 (`content/cars/nissan-r32-jtcc.json`): four driven wheels (`FourWheelDrive`: a one-way coupling that holds with the throttle and lets go with the brake, by the gear where the car says so, and the other axle's own differential; the automatic gearbox and traction control watch all four wheels), and the differential's lock by the brakes (`DifferentialData::ByBrakes`). The local GT-R Nismo drives like the web's to the last bit. Found on the way: wheels turning at no number at all (a car that has blown up, in the step before it is put down again) left the port's car without fuel; they no longer do, on any car. Not as the web: a mod car's rev lights and the force feedback's shift cue follow its own shift point, as an engine that turns slower than its base car's (the Bonneville, 5,100 rpm) never lit them. Still left out of the garage: the parts listed above | L | Each car's data and drives identical to the web's |
| [x] | **6.8** Catch up with upstream: the port's reference is the web game as of our base (`0497b3c3`), and upstream (`librecorsa/librecorsa`) is 1,512 commits ahead (2026-12-18), 334 of them in `src/lib/sim`, audio, input and tracks. Part 1: what the circuits imported with upstream's porter need, so they drive in the port as in the web: `metadata.mesh.scanRunoff` (only the road collider fitted at load, `0c90ccf25`), the ground-building changes (`e13b77c6a`, `07931abf4`: results unchanged or not), drawn barriers as walls within areas (`80b6122c3`, with step 6.3), Monaco's solid rails (`c0abd9c9a`). Worked on the branch `feat/upstream-catch-up`, merged when the user has driven it, and only up to upstream's `main` of 2026-12-18 (`0c8c1a1db`). Part 1 done: drawn barriers as walls in some areas only (`barrierAreas`), rails drawn in short faces as walls where they join into a run (Monaco's; `sim/walls`), `scanRunoff` (there since step 6.9) now checked against the web's, and circuits built with their road fitted, seams filled or scenery cut already (`roadFitted`, `seamsFilled`, `sceneryCut`) not done again; the ground-building changes give the same ground. Left out: the rules for the hosted circuits' drawn surfaces (`drawn-surfaces.ts`), as before; the pit lane's new way in (`turnsIn`) and limit lines wait for the pit lane (milestone 8). Part 2: every reference tool run again on upstream's code, each difference ported (physics, tyres, driving aids, force feedback, sound, HUD, settings, content browser), one area a commit. Its first piece, the car, done: every change that upstream made to the physics, tyres, driving aids, computer driver and garage for the cars that the port has. Among them: more than one turbo, a wastegate, the rev limiter's band, the coupling on the overrun, the tyre's cliff in its wear, steering torque about the real kingpin; the player's traction control and ABS on a car that raced without (they cut sooner, and the ABS pumps), none of either on the Pro preset where the car had none; a computer driver that brakes by its plan's slope and learns how fast each corner can be taken (`sim/corner_learning`); a handbrake in the player's inputs; nine new garage dials (caster, differential on power and on the overrun, boost, final drive, centre lock, track, body stiffness) and upstream's new sheets, which take rows away too: the Scirocco and cars made on it keep only tyres and alignment, TC and ABS, and fuel (`--full-garage`, our own, has the old rows back). The references come from upstream's code, the traces too. Left out: what only other cars or later milestones need (gear sets, a motorcycle's gearbox, `progressiveRate`, `gasCurve`, `upshiftClutch`, `liftNormalToAir`, a hybrid's run-up, plank contact, the rear tyres' own wear, race fuel, the qualifying slot, the computer drivers' detail levels, the wheels' hub visuals) and the counter of hard wall hits. Its second piece, force feedback and controls, done: the force's shaping, buzzes and direction test, the wheel's reading and the menus' navigation gave the same on upstream's code already (its changes there are in how a browser reaches the wheel); ported are the keys' steering sensitivity, the steering assist's grip margin up to 3 % only (it was 25 %), the stick that steers (left, or right with the pedals on the left one), the handbrake's key (Tab), no help for the keys' pedals on the Sim level, and the new texts in Settings. Left out: the keys' layouts and the arrows given to the car's menu (MFD), which the port hasn't yet, so W A S D and the arrows both drive still; choosing one's own keys and buttons, and with it a handbrake on a gamepad, a wheel or a USB lever; the car's extra switches and the tow to the pits; the hint for a wheel still on its startup USB id (the port knows the G29 only). Driven by the user in both versions and taken (2026-12-24). Its third piece, laps and HUD, done: the instrument, the lap timing, the delta and the map show the same on upstream's code (its changes there are in how a browser redraws them); ported are the two new warnings at the top centre for a car driven alone, "Wrong way" and "Low fuel" with the fuel a lap takes (`hud/hud_notices`; the second waits for races, as nothing else burns fuel, in the web neither), and the question before Main menu ends the drive (such a question now starts on the safe choice each time, not on the one taken the last time, the one in Settings too). Left out: what the port hasn't yet (kept laps with their mod car, hard hits and damage, for milestone 9; races, replays, the pit lane, in which a car is never going the wrong way, and towing a stuck car, for milestone 8), and the note that the autopilot or the free camera has the controls. Its fourth piece, sound, done, the car's first: the drives recorded before sound the same on upstream's code; ported is what its newer sound banks bring (`audio/sound_bank`): turbo loops at their own gains with a blow-off, the gearbox's whine by the driveshafts, the whine of the pair of gears in use and each pair's mesh, the traction control's and the limiter's sound per view, a car with no wind. Such a bank was refused before. And a fault of ours: a bank's traction control was never heard, though every car of the web's sounds it. Left out: the least speed for that sound and a car's own level of wind (`tcSoundMinKmh`, `windGain`), set only for cars the port hasn't; sweeps kept in step (`lockstep`), as recorded sweeps aren't played; tearing down a sound graph, which the port does by dropping it. Then the menus' own sounds, off until turned on in Settings › Audio: `audio/ui_sound` is the web's `ui-sound.ts` over its recorded sets (piano, desk, marimba) with its room, saturation and limiter, next to Chromium's own output (`tools/ui-sound-reference.ts`) within a ten-thousandth of the loudest; `app/ui_cues` picks the strongest cue of each press, as `useUiSound.ts` does. Left out: its fourth set, made in the browser when the files don't load, and the cues that nothing here brings about yet (holding a button). Its fifth piece, the other settings, done: the cap on the frame rate (`core/frame_pacer`, which picks the same frames as the web's; here the program's own timer comes round at a multiple of the cap, so the frames are evenly spaced on any screen, and the player's hands are read each time round, drawn or not) and the slim size for the HUD's warnings. Left out: the settings of what the port hasn't yet (`carMirrors` with the mirrors, milestone 7; `raceMessages` and `maxVisibleCars` with races, milestone 8). Its sixth piece, the content browser, done: it comes back as it was left up to ten minutes ago (search, picks, sort, card and scroll), or on the car or circuit now in use if that changed meanwhile; it opens scrolled to that card; the white edge and check are the one in use, a short line under a card says the pane shows it; the cursor goes on to the next card when one leaves the wall; and a car picked but left without "Choose car" is taken, as the web's now is, with a notice. Of our own: Drive while something still loads waits for it, where it started the old car and stopped it again. Mod packages: the three new classes (Hypercar, Stock Car, Formula Student; GT3 is called GT now), up to 128 liveries a car, and upstream's newer cars known by name. Left out: the wall's tiles coming in one after another. With this part 2 is done. Local circuits re-imported with upstream's importer (2026-12-21): its defaults (`scripts/mods/lib/circuit-build.ts`: 1 m rows, banking limits for circuits tagged oval) fixed Monza 1966; the test course needed `maxCrossfall` 0.7 and `roadResidualM` 1.5, RISE `crestMinRadiusM` 20 and `profileSmoothSamples` 0.6. Part 3, a check in the importer, is step 6.14 now. What waited for milestone 7 came with it: the car's mirrors and their setting (7.9), the drawn wheels on the physics' hubs (7.8). | L | Part 1: circuits built with those settings give the web's ground and walls to the bit; part 2: all references made from upstream's code pass |
| [x] | **6.9** The circuit importer fixed, fully automatic (for upstream, a PR when finished). Spa's La Source comes out wrong on upstream's importer with its defaults: the centreline and road width cut the hairpin across Assetto Corsa's concrete wall round the apex (pit exit), and the generated walls (`Track_Collider_Wall_Left/Right`) stand on the exit kerb, across the runoff's mouth, and flush with the apex; a car using the kerbs stops there (the web game too). Upstream has no hand settings for Spa, and per-circuit settings aren't the answer. Branch `fix/importer-spa` on upstream's `main`, worked in the `~/.cache/librecorsa-upstream` worktree. Spa corrected by hand in its GLB (local only, Kunos content) as the reference; `scripts/tracks/port_ac_track.py` changed and Spa re-imported until it matches; then the other local circuits and those upstream tunes by hand, none worse. Done, judged on Assetto Corsa's own physics meshes instead of a hand-fixed Spa: 11 commits on `fix/importer-spa`, whose circuit importer (`scripts/tracks`, and `circuit-build.ts`, `importer.ts` and the three circuit importers in `scripts/mods`) is also on this branch, without upstream's newer `src/`; a circuit imported here comes out the same but for the AI's racing line, which the older code optimises. Left for later: the test course's tunnel, its inner edge at about 5,000 m, and strips by its banking's walls up to 0.3 m under the drawn ones; two jolts on Monza 1966's oval bridge (6,991-7,005 m). Tools: `tests/drive_probe_test.cpp` (sweep, walls on the road, dump for pictures) and the slope probe | L | Spa imported with no settings matches the hand-fixed one (walls, edges, no wall on road or kerbs, the sweep clean, upstream's AI laps pass); no other circuit gets worse |
| [x] | **6.10** Gear lever shifts, which the web version doesn't have: the importer brings in the driver's `shift` animation and the car's `car_shift` (only the paddle ones, `shift_up` and `shift_dw`, come in now), and on a gear change the hand goes from the steering wheel to the lever and back, the lever with it where the car has its animation. The importer writes the shifting arm alone (`shift_lever`), as many clips have the body elsewhere, and `shift_car`; `content/car_driver` plays them with the car's own times. Cars imported earlier need importing again. The car's paddles themselves don't move yet | M | In the Lotus Exige S and the Scirocco, re-imported, the hand takes the lever at each shift and is back on the wheel after it, from outside and in the cockpit; cars with paddles are as before. They do, seen in both cars at three points of the clip and in a drive's first gear changes; the Scirocco has no animation of its lever, so the hand closes on one that stays still. The arm is found in all 70 lever cars of an Assetto Corsa install, and a paddle car comes out the same to the byte |
| [x] | **6.11** Bumper and hood cameras, in the camera key's cycle (chase, cockpit, hood, bumper, around the car) and Settings (`content/car_rig`, `content/hood_view`). The bumper is the web's `nose` view, at the model's `bumper` anchor, which every converted car already carries; the web leaves it out of its cycle, the port doesn't. The hood view, which the web version doesn't have, is worked out from the body as the car loads: on the middle, 12 cm ahead of the windscreen, 5 cm under the driver's eye or clear of a taller hood; no car needs importing again. Not from Assetto Corsa's `car.ini`, as first planned: the importer's own notes say its hood and bumper places land inside the dash and the engine bay. Both sound as from inside, as the web's `nose` does. The hood is kept as `"camera": "hood"`, which the web would read as no choice | S | In each local car both views see the road, with nothing of the car in the way; the bumper's place equal to the web's. They do: lines of sight across the picture meet nothing of the car in all eight (the GT-R Nismo too, which can't be driven yet), and pictures of the seven that drive |
| [x] | **6.12** Brake lights: the lamps the model lists (`extFx.emissives`; Assetto Corsa's `lights.ini` and CSP's `ext_config.ini`) glow while braking, by day too, as `car-ext-lights.ts` lights them, each part of the car with its own glow; for cars without the list, `car-headlights.ts`' search by name. Done before 6.8, against upstream's newer code (its `main` of 2026-12-18), as it has rewritten both files. `content/car_lamps` (which parts are lamps, the glass that shares their material, how bright), `content/car_signals` (all of the web's signals, their lags and blinking: the headlights', turn lights' and switches' wait for their keys), `content/extfx_values` (the notes a model carries); the renderer gives each part its glow without copying materials. `tools/lamps-reference.ts` runs the web's code in upstream's tree. `--braking` with `--view` pictures the lamps lit. The importer (`ac_ext_config.py`) no longer lights the tail lamps by day, the first headlight without the switch, or a lamp its author turned off; cars imported earlier need importing again for it. Left for milestone 7: the lamps' glare and flares, tail lights and headlights at night (by name and refracting), race number panels, the clearing of dark lamp covers, their reflection in a wet road | M | Which lamps glow, and how much, equal to the web's, to the last bit, over made-up cars and the 8 local ones; seen on each of these |
| [x] | **6.13** The car's own instruments working, in the cockpit view and from outside. Done before 6.8, against upstream's newer code (its `main` of 2026-12-18), as 6.12 was. Part 1, what the models carry: the texts of digital dashes (`digitalItems`), shift lights (`revLeds`), warning lamps, odometers and the steering wheel's screen, as the web's `ported-wheel-dash.ts`, `ac-digital-items.ts`, `steering-display.ts` and `car-ext-displays.ts` have them. `content/car_dash` finds them in the model as it loads and says each frame which parts glow, how the needles stand and which screens changed; `content/dash_page` lays out the pages; `app/screen_painter` paints them and the renderer renews the pictures in the frame's own commands. Part 2, needles: the importer reads Assetto Corsa's `analog_instruments.ini` (its tables, or `ZERO` and `STEP`) and writes `extFx.instruments.needles`, with a `curve` of our own that the web ignores in favour of two end angles; cars imported earlier need importing again. The importer also no longer hands a whole cockpit to clips that only list it, which had cost the Lotus its shift lights. Unlike the web, an odometer's figures are drawn into the dial's own picture where CSP places them (the web's cover the whole dial). `tools/instruments-reference.ts` runs the web's code in upstream's tree. Dark as in the web: clock, water and ambient temperature, boost and race position in digital dashes. Left out: scriptable screens (`extFx.displays`), the wheel screen's pop-ups and DRS sign, the hosted cars' own dashes, speed from the driveshaft and pulsed rev counters, needles for oil pressure, battery and clock, a needle that keeps the maximum | L | Texts, shift lights and needle angles equal to the web's, over made-up cars and the 7 local ones imported again; in the cockpit of the Scirocco the needles agree with the HUD, in the Audi's its digital dash does. They do, seen in pictures of all 7; the wheel's screen only on a made-up one, as no local car has it |
| [ ] | **6.14** An importer check for upstream (it was 6.8's part 3; an outward change, offered to the web project's owner beside the pull request of 6.9: the user decides on both, and nothing here needs it): after building, the importer compares the circuit's drawn road with the ground the cars drive on, as `tests/probe_slope_test.cpp` does, and warns or fails past a few centimetres, naming the stretches and the setting that likely fixes them (banking or crests). Today it says nothing, and its AI laps pass on a ground up to 1 m below the drawn road (test course and RISE on its defaults) | S | The importer flags the test course and RISE built on its defaults, and passes them with their settings |

### Milestone 7: graphics

The reference is upstream's newer code (`0c8c1a1db`, as in step 6.8) at its High setting, what a desktop shows by
default; Ultra's extras come last, if at all. Each effect is its own piece, can be switched off, and has its cost on
the graphics card measured on a real circuit. What can be compared number for number is (which parts cast shadows,
where the cascades lie, the curves of the sky and the sun, the pictures made in code); the rest by eye beside the
web's picture of the same place.

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [x] | **7.1** The sun's shadows: two cascades to 250 m in one 4096 x 2048 map (`golden-hour-environment.ts`, `SunLightShadow`), which parts of a circuit and a car cast them (`scene-builder.ts`: `shouldMeshCastShadow`, the packages' `castShadow`, `noShadowMeshes` and `noShadowMaterials`), cut-out leaves and fences with their holes, edges softer the farther the caster (`soft-sun-shadow.ts`), the soft dark patch under a car (`contact-shadow.ts`) | L | The car, trees and stands throw shadows that hold still while driving; the casters and cascades are the web's |
| [x] | **7.2** Trees and leaves: alpha to coverage (`alpha-coverage.ts`), leaves matt, lit alike from both sides and kept whole far away (`leaf-shading.ts`) | M | Trees at Spa and Monza no longer shimmer or thin out with distance |
| [x] | **7.3** Graphics settings: Quality (Low, Medium, High), Render resolution, Sharpen, Driver body, each saved as the web's, and what each turns off (`adaptive-quality.ts`: `presetPlan`); the scene drawn at its own size and scaled up. Automatic quality only if a real card needs it | M | Each preset looks and costs what it should; changing one while driving is seamless |
| [x] | **7.4** The road and the ground: the asphalt's grain and rubbered line, `surface-detail.ts`, `ground-detail.ts`, `asphalt-sheen.ts` and `track-state-map.ts`' dry half (the marks that tyres leave), Road detail blur | L | The road reads as a road from the cockpit at speed, on the Test Pad and on imported circuits |
| [x] | **7.5** After-effects: the glow round bright things (bloom), ambient occlusion (`screen-ao.ts`), the low sun's glare (`sun-glare.ts`), the blur at speed; each with its place before the tone mapping. Also cables kept a pixel wide (`wire-aa.ts`) | M | Pictures beside the web's agree; the cost of each is known |
| [x] | **7.6** Paint and glass: orange peel (`paint-finish.ts`, `car-surface.ts`; the metal flake, too, until upstream took it out as a fault, `c9e99c29c`), cloth, brushed metal, glass at grazing angles, dirt; what the web corrects in cars' materials and dark cabins (`ported-car-materials.ts`, `cabin-albedo-floor.ts`) | M | The cars beside the web's from four sides |
| [x] | **7.7** Live reflections: the surroundings drawn into the car's cube as it drives (`car-reflection-probe.ts`), a face or so a frame | M | Kerbs, walls and trees pass over the paint; no late frames |
| [x] | **7.8** Wheels, driver and cameras: blurred rims (`wheel-blur.ts`), flattened tyres (`tyre-deformation.ts`), the stand-in driver for cars without one (`driver-figure.ts`), the rest of the driving cameras (`camera-modes.ts`) and their shake, with its slider (`cameraBuffet`). Two commits: the wheels, tyres and driver, then the cameras | L | A lap in each camera on the Scirocco and a converted car |
| [x] | **7.9** Mirrors: the cars' own (`wing-mirrors.ts`) and the HUD's (`virtual-mirror.ts`), with the setting | M | The road behind shows the right way round, at a known cost |
| [x] | **7.10** Time of day: the sun's place, colour, fill, haze and exposure through the day (`setConditions`), the physical sky (`physical-sky.ts`) and the reflections made from it, a choice of hour before driving | L | Every curve is the web's; dawn to dusk at Spa without a jump |
| [x] | **7.11** Night: moon and stars (`night-sky.ts`), headlights and their beams, tail lights and lamp glare (`car-headlights.ts`, `headlight-cones.ts`), dark lamp covers cleared and lit number panels (`car-ext-lights.ts`), both from step 7.6, the circuits' own lights (`circuit-night-lights.ts`, `venue-night-lighting.ts`) | L | A lap at Spa at midnight can be driven by the headlights |
| [x] | **7.12** Particles: tyre smoke, dust, grass and gravel, exhaust flames (`visual-fx.ts`, `car-ext-particles.ts`), marks on paved run-off (on the road: step 7.4) | M | A spin leaves smoke and marks; the cost holds with the most particles |
| [x] | **7.13** Rain to look at: wet road, drops, spray, water on the windscreen and wipers (`rain-fx.ts`, `tyre-spray.ts`, `windscreen-water.ts`, the wet half of `asphalt-sheen.ts`). The weather that brings it is milestone 8's; until then by a setting | L | A wet lap looks wet; dry costs nothing more |
| [x] | **7.14** The racing line on the road (`racing-line-visual.ts`), with its settings | S | It lies on the road and its colours are the web's |
| [x] | **7.16** The crowd in the stands, with its camera flashes (`crowds.ts`): found while comparing pictures, not in the first list | M | Laguna Seca's stands are full, as the web's |
| [x] | **7.15** Clouds (`webgpu/clouds/`, or the simpler sky's): last, and only if they keep the frame rate | L | Clouds that drift, at a known cost, and off without a trace |

- **7.1** (done 2026-12-24): which parts cast and which lie on the ground, and the cascades, compared with the web's
  code. On the RX 6600 at 1920 x 1080 the shadows with their soft edges cost 1.4 ms a frame at Spa's start and 2.0 ms
  at Laguna Seca's, so the web's kept maps of what stands still (`static-shadow-fit.ts`) aren't ported: nothing needs
  them yet. The patch under a car lies on the mean of the ground under its wheels; the web also asks for the ground
  under its middle, which here belongs to the simulation's thread. The tyres' own patches
  (`tyre-contact-shadow.ts`) came with step 7.8. Left out: Ultra's finer maps. `--shadows none|even|soft` draws them so whatever the settings say.
- **7.2** (done 2026-12-24): which materials are leaves, sparse (fences, nets, wire) or other cut-outs, compared with the
  web's code; the picture by eye beside the web's at Laguna Seca. No cost to measure on the RX 6600. Not here:
  `scenery-instances.ts` and `scenery-detail.ts`, which are only for RISE Motordrome's own files, sealed and not to be
  ported; fences that fade to a veil far away (`fence-far`), only without several samples to a pixel: done in step 7.3.
  As in the web, skid marks that a circuit's import didn't mark as paint (`depthOffset`) are taken for leaves and come
  out thick and black from afar (Laguna Seca's `marks`): the importer's to mend.
- **7.3** (done 2026-12-24): High has four samples to a pixel and soft shadows; Medium FXAA and shadows with even edges;
  Low FXAA and no shadows. The scene is drawn at its own size, graded, and brought to the window's by the last pass
  (FSR 1's EASU and RCAS on Medium and High, plainly on Low); what each choice asks for is compared with the web's code
  in 648 cases. On the RX 6600 at 1920 x 1080, at Spa's start and the card's clock taken as 2500 MHz: High 3.05 ms a
  frame, Medium 2.27, Low 2.01, and at 70 % 2.14, 1.79 and 1.12. A change while driving took 0.6 to 6.2 ms. Bloom,
  ambient occlusion and reflections join the presets with their own steps. Left out: automatic quality, which this card
  doesn't need, and Ultra. Found on the way: see-through parts are now laid in the web's order, by how far into the
  picture they are instead of how far away, or a fence hid the stand behind it; and a drag on the scene, which Qt
  sometimes kept to itself, or which went on after the button was let go.
- **7.4** (done 2026-12-24): which materials are road, kerb, gravel, grass or concrete, and which have a closer picture,
  compared with the web's code on made-up circuits; the squares the marks are kept in, and every triangle of rubber,
  skid marks, dirt and marbles that twelve made-up drives lay, the same to the last bit. The shading by eye beside the
  web's at the Test Pad and Laguna Seca, and the rubber line's picture against Chromium's canvas (1 to 2 levels of 255
  apart on average, at Spa and the Test Pad). On the RX 6600 at 1920 x 1080 and 2500 MHz, at Spa's start: High 3.24 ms a
  frame (3.05 before), Medium 2.63 (2.27), Low 2.08 (2.01; it has neither the scans nor the marks). Left out: Ultra's
  extras (`grass-edge.ts`, the off-road map, parallax) and the slightly softer light on rough concrete; puddles and the
  drying line are the wet half, step 7.13's.
- **7.5** (done 2026-12-24): how much the low sun dazzles and what each effect at speed comes to are the web's to the last
  bit, and each preset's effects the web's. The glow, the darkened creases (both switched off and on in both programs) and the
  blur at speed by eye beside the web's on the Test Pad. On the RX 6600 at 1920 x 1080 and 2500 MHz, at Spa's start:
  occlusion 0.57 ms a frame on High and 0.21 on Medium, the glow 0.27 (High only), the effects at speed under 0.1; in all
  High 4.12 ms (3.24 before), Medium 2.94 (2.63), Low 2.04; Laguna Seca's High 3.88. The effects at speed are off until
  asked for in Settings › Display › Camera (the camera's shake came with step 7.8). Which cables are kept a pixel wide is
  compared with the web's code on made-up circuits, with one difference on purpose: the web takes every tube for a
  hexagon, so the thick, many-sided cables of a bridge (High Speed Ring's) pass for wires there and vanish far away; here
  a tube's normals say how thick it is.
- **7.6** (done 2026-12-24): what is made of a car's materials, how much a dark cabin is lifted and how a car gathers dirt are
  the web's to the last bit on 200 made-up cars and 30 made-up drives. The shading by eye beside the web's: SLS, GT-R, Lotus
  and Scirocco, clean or dirty, from two to four sides. The loader also learnt what the web's always knew: pictures that
  repeat (`KHR_texture_transform`) and those that say where a surface reflects and is lacquered; without them converted
  cars had blotches on their paint. On the RX 6600 at 1920 x 1080 and 2500 MHz, at Spa's start with the car 8 m away:
  High 4.5 ms a frame (4.1 before), Medium 3.0 (2.9), Low 2.2 (2.1); a view of the circuit alone costs what it did, as
  its shader is built without the finishes. Low has none of them, as in the web. One difference on purpose: the web takes
  a car's lowest point for the ground, which leaves the Scirocco clean however dirty it is; here it is the road under the
  wheels. The wet look comes with step 7.13. Lamp covers and number panels moved to step 7.11: both need its lamps.
- **7.7** (done 2026-12-24): on Medium and High a car reflects the circuit around it, drawn from its middle up to 350 m
  away, one side of the cube a step, then the blurring for rougher surfaces: seven steps a round, as often as in the web to
  the frame (30 made-up drives), slower while the car stands. Low reflects the sky alone, as in the web. Beside the web's
  with the car made a mirror in both: the same boards and lines in the same places. A broken pixel is made black before the
  blurring, or the whole car would go black. Parts of the circuit outside a picture are no longer drawn at all. On the RX
  6600 at 1920 x 1080: 0.04 ms a frame on average, 0.5 ms in the dearest one (at 2500 MHz), nothing measurable on the
  processor, no late frames on a lap's start at Spa and Laguna Seca. The wet road will use the same cube in step 7.13.

- **7.8**, wheels and driver (2026-12-24): each wheel turns about its tyre's own axle; at speed its rim blurs, or a disc of the
  rim's colour comes in where the model has no blurred one; a driven car's tyres lie flat on the road that is drawn, over kerbs
  too, are pulled about by their grip and darken the ground under them; the tread shows its wear, heat, graining, blisters and
  dirt. Compared with the web's code: 24 made-up models' wheels, 50 made-up cars' tyres on made-up ground, the shader's vertices,
  and how the tyres stand in all 268 test drives, to the last bit. One difference on purpose: a blurred rim made of several
  parts on a wheel that had to be straightened is lost in the web, and shows at rest and goes at speed. A car whose model has no
  driver gets the web's helmet and figure (the Skyline and the test Bonneville here), whose arms hold the wheel as the web's do
  in 30 made-up cars; its shapes are the web's own, taken from its code into `cars/stand-in-driver.glb`. Left out: the visor's
  coloured film. On the RX 6600 all this costs 0.05 ms a frame with the car 4 m away.

- **7.8**, cameras (2026-12-24): the web's driving views but the ones beside the track, which come with replays (milestone 9).
  The camera key goes cockpit, dash, T-cam, hood, bumper, chase close, chase, chase far, around the car: the web's round with
  the port's own three in it; Settings also has the shoulder, low chase and helicopter views. The views on the car shake with
  the road and on kerbs (not those at the driver's head, as the web's own default holds it still), the Camera shake slider adds
  to it, and a closed cabin is exposed 1.6 times brighter. Every view is the web's camera to 1e-8 in five made-up drives over
  bumps and kerbs, and their places on 40 made-up cars. The port still starts behind the car, not in the T-cam as the web
  does, and a view that a car's model has no place for isn't offered. Left out, as they weren't in this plan: the driver's
  own field of view (`cockpitFovDeg`), the neck, the helmet camera, looking around with the right stick
  (`head-motion.ts`), and moving the seat (`camera-nudges.ts`).

- **7.9** (done 2026-12-24): the mirrors on a converted car show the road behind as its driver sees it in them, aimed as a
  driver would set them, from one picture that has no more in it than they reflect. The HUD's mirror is the web's strip at the
  top of the screen; Auto keeps it for races, which come with milestone 8, so until then it shows only when set to Always.
  Two settings: Car mirrors (3D), which follows the quality until chosen (off, and dark glass, on Low), and Virtual mirror
  (HUD). Compared with the web's code: the glass, its aim, the window and from where it is seen on 60 made-up cars, how often
  it is drawn, and when and where the strip is there; and by eye beside the web's cockpit in the GT-R and the Bonneville. At
  Spa on the RX 6600 the car's mirrors cost 0.08 ms a frame, and the strip as much again (at 2500 MHz). Found on the way:
  what lay behind the scene's camera, away from the sun, was drawn in the shadow in the car's reflections (step 7.7) and
  would have been in the mirrors. The player's own car is in neither, as in the web. Left out: a screen in place of a mirror
  (`extFx.mirrors` with `isMonitor`), as no car here has one, and the mirrors of the web's own cars.

- **7.10**, part 1 (2026-12-24): the hour. The eight times of day of the web, on the title screen's and the pause menu's new
  Conditions page, and how fast time passes there (still, or 1 to 60 times as fast). **Drives now start at midday**, as in the
  web, or at a circuit's own time; before, it was always the golden hour. The sun's course, light, haze, exposure, sky,
  moon and stars, the air's and the road's temperature (so the tyres': the road has 50 °C at midday, 41 °C before) and the
  colours of dusk and night are the web's in 700 made-up skies, clear, cloudy and in rain. The sky's picture that cars reflect
  is made again as the sun moves on. Beside the web at Spa from dawn to night the pictures are alike but for the headlights
  (7.11). Left out: the colours of three circuits that only LibreCorsa has (Monaco, VIR, Qiddiya). Clouds and rain are in the
  curves but could not be chosen yet: see 7.13 and 7.15.
- **7.10**, part 2 (2026-12-24): the physical sky. Medium and High show the web's sky made from the air itself, also in the
  cars' reflections and the mirrors; High adds the haze that the air puts before far things. Low keeps the plain sky. In
  1,897 directions at many hours and weathers the sky is at most 1.7 % from the web's (0.14 % on average), the haze at 868
  places at most 0.7 %. Different on purpose: the web works out the sky's tables at each start, here they come with the
  program (1.7 MB), so starting takes no longer and weak cards need nothing special; and the web leaves the haze out under a
  circuit's own start height, here it goes on. The clouds that the web draws in this sky are step 7.15.
- **7.11**, part 1 (2026-12-24): the headlights. They come on by themselves with the sun under 6° (and in rain, once there is
  any); L switches them, Y flashes the high beam while held, and on a gamepad pressing the left stick does both (a tap
  flashes, holding it half a second switches). Two beams with the web's dipped shape light the road, the circuit and the
  cars on High, one for both lamps on Medium and Low; the lamps' glass shines, front and tail lamps have their glare, and
  dark glass over a lamp is made clear. Where the lamps are is found as the web finds it: from the mod's `lights` or
  `emissives`, else by the parts' names, else from the car's class. Checked on 48 made-up cars in 576 poses against the
  web's code. Beside the web at Spa and the Test Pad at night the pictures are alike, and the autopilot drives Spa at
  midnight by them. At Spa on the RX 6600 the beams cost 0.4 ms at night, and at most 0.1 ms by day. Different on purpose:
  U is the usage display here; and where a mod's list has a lamp in the cabin (the converter does that) or in the middle
  of the car, the port passes it over, and a colour listed as dim doesn't dim the beam (the web's Audi has a quarter of
  the light). Left out: what only LibreCorsa's own cars need (their own places for lamps, masks of the glass).
  Found on the way: a car whose axles aren't evenly round its model's origin stood that much too far ahead or behind (the
  Audi 10 cm, the others 1 to 7 cm).
- **7.11**, part 2 (2026-12-24): the other lamps that mods list. Headlamps described by what is inside and before their glass
  (`refractingHeadlights`), number, class and flash panels (`ledPanels`; no car here has one), and the glare of reversing,
  turning, cornering, number plate and extra lamps. The light is the web's to the last bit on 24 made-up cars. Different
  on purpose: no glare for a lamp in the cabin or left in the middle of the car (the web's Skyline has one burning inside
  it). Flags on the panels came with 8.14. An importer's fault seen on the way, in the web too: it reads
  lamps' places as from the model's origin where some mods mean the centre of gravity, so the fuel Bonneville's glare is
  half a metre under its lamps.
  **Not ported: the circuits' own lights** (`circuit-night-lights.ts`, `venue-night-lighting.ts`). They are lists for
  circuits that only LibreCorsa hosts; every circuit that can be driven here is lit by the moon and the headlights in the
  web too. They belong with that content, should its owner allow it (constraint 1).
- **7.12**, part 1 (2026-12-24): what the tyres leave. Smoke where they slide on the road, dust, stones, clods and blades
  of grass beside it, dust off paved run-off, and the furrows and marks there (`visual-fx.ts`, `offtrack-debris.ts`). All of
  it is worked out in `sim/car_particles` and is the web's to the last bit on made-up drives. The graphics quality says how
  much there is; it is seen in the mirrors too. `--effects` makes it happen on a standing car. Different on purpose: the
  marks beside the road darken with the day, as the web's glow at night. Of the most smoke, seen from 7 m on High: 2 to 3 ms
  a frame on the RX 6600; from 14 m, 0.1 ms. Ultra's particles on the graphics card are left out.
- **7.12**, part 2 (2026-12-24): the flames, exhaust smoke, brake dust and brake sparks that mods list
  (`car-ext-particles.ts`): `content/car_fumes`, the web's to within its single precision on 24 made-up cars. Of the cars
  here the Audi and the Skyline spit flames, the Scirocco and the fuel Bonneville smoke at a crawl. Different on purpose:
  the flames thin out towards their tip (the web works that out, but a texture read from the wrong channel leaves them
  solid cones), and smoke and dust are soft puffs, not hard balls. The smoke of a damaged engine came with 8.5. Not ported: **the sparks off a car's floor** (`floor-sparks.ts`): only the Formula cars give them off, and none of
  those runs here yet (hybrid drive; their content is LibreCorsa's). They come with the first one.
- **7.13**, part 1 (2026-12-24): the weather itself. The plan left it to milestone 8, but a road that looks wet should also
  grip as wet, and the wet tyres were ported long ago. Conditions now starts with Clear, Overcast, Light rain, Heavy rain,
  Drying and Dynamic; water gathers on the road and in its hollows, runs off, dries, and is swept off the line by the car.
  It is the web's to the last bit, alone (45 runs) and in seven drives. Clear weather is the web's now too, which changes a
  dry drive a little: a light wind from the east (8 km/h) and air as thin as its warmth makes it. Left for milestone 8: the
  player's own forecasts, the rubber laid on the road, and how strict tyres and rain are. To come: part 2 the wet road, its
  surroundings and the cars; 3 falling rain; 4 the tyres' spray; 5 the windscreen.
- **7.13**, part 2 (2026-12-24): the wet look. The road goes dark and shiny with the water that the simulation has on it,
  drier along the racing line and where tyres have just rolled; puddles stand in its hollows (Medium and High) with rings
  where drops fall, and it mirrors the car's surroundings, tail lamps as long red streaks and, on High, the pool of light
  before headlamps. Everything beside the road gets wet in its own way (paint slick, concrete dark, grass matte), and the
  car's body gathers drops, which run off it at speed. The hollows, the choice of lamps, the marks in the water and the
  kinds of surface are the web's, checked against its code; the shaders were only compared by pictures: Test Pad and Spa
  by day, golden hour and night, in light rain, heavy rain and drying, are alike. A dry road costs what it did (4.5 ms at
  Spa on High on the RX 6600; a dry and a wet version of each program are made at loading); heavy rain adds 1.2 ms. In mirrors the road
  reflects the sky alone. Not ported: the wakes in puddles (Ultra only).
- **7.13**, part 3 (2026-12-24): falling rain. Up to 4,800 streaks fall round the camera (1,200 on Low, 2,800 on Medium), slant
  with the wind and rush towards a moving car, never inside a closed one; the day, the sun through the clouds and the
  headlamps light them, and by night the beams themselves show in the rain. All that the shaders are given, where a car
  keeps rain out and what is cut off a streak there are the web's, checked against its code, and the pictures are alike. It costs
  0.1 ms or less. As in the web, mirrors and reflections have no rain. Not ported: rain lit by a circuit's street lamps
  (milestone 8's circuits' lights) and the splashes on the ground of Ultra.
- **7.13**, part 4 (2026-12-24): the tyres' spray. On a wet road the rear tyres throw up jets, the front ones a low wash, and
  a plume of mist hangs behind the car, thicker with speed (from 32 km/h, whole at 160) and water; it drifts with the wind,
  glows red in the tail lamps by night and white in headlamps. Puff by puff it is the web's to the last bit in four made-up
  drives, as are its wisps and what its shader is told of the light. The pictures were compared with the spray of 200 km/h
  forced on a standing car in both. It costs about 0.1 ms. Other cars' spray comes with other cars (milestone 8); the
  sheets of water from deep puddles are Ultra's, not ported.
- **7.13**, part 5 (2026-12-24): water on the windscreen, and the wipers. Drops land on the glass before the driver, grow,
  run down it or up it with speed, leave beads behind, and bend what is seen through them; between them lies a film of
  fine ones. The rain turns the wipers on, slow, fast or now and then; they push the water aside. The side windows have
  their own drops, and in an open car it is the visor that gets wet. The glass that is found in a car, every drop, the
  film, the wipers' switch and what the shaders are told are the web's to the last bit, in 50 made-up cars, eight drives
  and 24 pictures' worth of numbers; the shaders were compared by pictures. On purpose otherwise than in the web: the
  blades wipe where the car's own wipers really go (the web wipes one arc in the middle whatever the model does, and
  turned the Audi's wiper through its dashboard); "windscreen" in a part's name no longer makes it a screen (the Lotus);
  and nothing inside a closed car looks wet from the driver's seat. Dry it costs nothing, in heavy rain at Spa nothing
  to speak of on High and 0.1 ms on Low. The HUD's foot now shows the weather as the web's does: the hour if it moves,
  how wet the road is, air and track. Not ported: dirt and insects on the glass, tear-offs and the drops that Ultra has
  the graphics card move. No car that runs here is open, so the visor was only tried on a closed one.
  The self-test now draws every preset from the cockpit in heavy rain, which showed a mistake of parts 3 and 4 in how the
  rain and the spray were drawn (against Vulkan's rules, though drivers let it pass): mended.
- **7.14** (2026-12-25): the racing line. Marks lie on the road along the car's own line: green on the throttle, amber to
  lift, red to brake, live up to 350 m ahead for the speed the car has, and by the guide's zones for the rest of the lap.
  They follow the tyres' grip, the fuel and the water on the road (`sim/live_guide`, the web's `live-braking-guide.ts`),
  and nothing that drives a car reads them. Settings (Driving, Assists) has the web's options: the whole line or braking
  zones only, its length, colour, shape, warning and opacity, and thin lines along the road's edges. R shows and hides it,
  and the Sim level turns it off. What is drawn equals the web's to the last bit (`tools/racing-line-reference.ts`). It
  isn't measurable at Spa: about 3.0 ms a frame with and without it. Otherwise than in the web, marks already passed go
  back to their zones' colours at once. The road's edges also show in the pit lane, which the game knows of from milestone
  8 on; so does the web's pit guide. The target speed and braking cue belong to HUD layouts not ported.
- **7.16** (2026-12-25): the crowd. People sit on what a circuit's materials call seats or stands, at most 16,000, and two
  marshals stand at each marshal post, or single ones behind the barriers along the lap where there is none. A circuit
  with a crowd of its own keeps it. They look after a passing car, get up, clap, wave and cheer. Drawn within 230 m on High and 140 m on
  Medium, not on Low, in the main picture only (no shadows, mirrors or reflections), all as in the web. Cameras flash at
  night with `--crowd-flashes`; off otherwise, as in the web, where players found them distracting. Who sits where, and
  whom each frame draws, equal the web's to the last bit, on made-up circuits and on the 12 local layouts
  (`tools/crowd-reference.ts`). At Laguna Seca's full stands it costs up to 0.3 ms a frame on High. Otherwise than in the
  web, nobody flashes by day (there a chance of exactly nought does), and the crowd keeps moving in a pause. The flag
  panels at the posts came with 8.14.
- **7.15** (2026-12-25): the clouds. On Medium and High they have depth: which kinds there are, how high and where is picked
  anew each time the weather starts (`--cloud-seed N` for the same ones again), and they drift with the wind, the higher
  the faster. Compute shaders find one pixel of each 4 x 4 in a frame and keep the others from the frames before; on High
  they also shade the ground softly, in maps seen from the sun. The recipes, the noise and the light in them were
  checked against the web's own code (`tools/clouds-reference.ts`, `tools/cloud-march-reference.ts`), the passes that put
  the frames together only by pictures beside the web's, cloud for cloud. Low has the flat clouds of the plain sky, which its wet road
  mirrors. At Laguna Seca, 1080p, they cost 0.6 to 0.9 ms a frame on High, 0.3 on Medium and nothing measurable on Low
  or where there are none. Otherwise than in the web: the web's shadows from the sun go wrong in its WebGL version, so that
  its closed skies are paler underneath and the ground has no cloud shadows; here they follow its WebGPU version, and the
  farthest map ends softly instead of in a line across the sky. The haze among the clouds goes on under a circuit's start
  height, and mirrors and reflections, which have no clouds, get a grey sky under a closed one. Moving clouds
  show a faint pattern up close, as the web's do. Not ported: shafts of light and the swirl at their edges (Ultra's).

### Left out of milestone 7, kept for later

What the steps above found and didn't do. None of it is a step yet; the last column says where it fits best.

| What | From | When |
| :-- | :-- | :-- |
| The driver's view: own field of view (`cockpitFovDeg`), the neck, looking around with the right stick (`head-motion.ts`; the right stick is throttle and brake by default here, so it needs a way round that), the helmet camera, moving the seat (`camera-nudges.ts`) | 7.8 | Done in 8.1, but for looking around (8.2) |
| The importer leaves out a car's `GRAPHICS_OFFSET` (`ac_ext_config.py`, `_pos_to_glb`), so lamps, flames and smoke can sit half a metre off (fuel Bonneville); its guess at wipers names the Scirocco's rear one. In the web too | 7.11, 7.12, 7.13 | With the importer; the cars must be imported again |
| Laguna Seca's skid marks (`marks`) are thick black streaks from afar: the importer, in the web too | 7.4 | With the importer |
| Flag panels at the marshal posts, flags on the cars' panels | 7.9 to 7.16 | Done in 8.14 |
| Own forecasts, rubber laid on the road, how strict tyres and rain are | 7.9 to 7.16 | Done in 8.15 |
| The other cars' headlights on the road at night (`opponent-beams.ts`) | 8.6 | With the race (8.10), if a night race shows that they are missed |
| The racing line's target speed and braking cue | 7.14 | Done in H.8 (GT-Like: the gear for the corner, "Brake") |
| The views beside the track | 7.8 | Milestone 9 |
| Automatic quality | 7.3 | If a weaker card asks for it |
| The gear shift paddles don't move | | Any time |
| The driver's visor's coloured film, a screen in place of a mirror, sparks off a car's floor | 7.8, 7.9, 7.12 | With the first car that has them |
| The circuits' own lights, and rain in them; three circuits' colour looks | 7.10, 7.11, 7.13 | With LibreCorsa's own circuits, if their owner allows it |
| Ultra: finer shadow maps, particles and drops moved by the graphics card, wakes and splashes in puddles, sheets of water, dirt and insects on the glass with tear-offs, shafts of light and swirls in the clouds | 7.1 to 7.15 | Only if wanted: the port follows High |

### Milestone 8: racing

The reference is still upstream at `0c8c1a1db`. The driver's own part comes first (8.1 to 8.3), as nothing in it needs other
cars; then what a race needs of one car (8.4, 8.5), of many (8.6 to 8.9), and the race itself. A race runs on the
simulation's thread and is compared with the web's field run in Node (`AiOpponentField`), as the drives are. The web's own
field is made of its hosted cars; here it races with the test car and the player's converted ones.

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [x] | **8.1** The driver's view, left out of 7.8: the field of view, moving the seat in the cockpit and dash views for each car (`camera-nudges.ts`, `onboard-views.ts`), the neck (`camera-rig.ts`, head movement "natural") and the helmet camera (`head-motion.ts`), with their settings and the seat's panel | M | Every view is the web's camera in made-up drives, with each of them on |
| [x] | **8.2** One's own keys and buttons (`bindings.ts`, `key-layout.ts`): choosing them for keyboard, gamepad and wheel, clashes shown, pedals on the triggers or either stick, a handbrake on each device, and looking around with the right stick where no pedal is on it (`free-look.ts`) | L | Every action can be moved and is kept; the DualShock 4 and the G29 drive with chosen buttons |
| [x] | **8.3** The in-car menu (`mfd-tabs.ts`, `mfd-input.ts`): its tabs, the car's dials while driving (traction control, ABS, brake bias, maps, differential), the keys' layouts that go with it, and the car's extra switches (`extra-switches.ts`) | L | A dial turned while driving changes the car as in the web |
| [x] | **8.4** The pit lane: being in it, its limit lines and new way in, the limiter, speeding, the box and the crew (`pit-lane.ts`, `pit-stop.ts`), the guide on the road (`pit-guide.ts`), the tow (`car-recovery.ts`); the racing line's edges off in it | L | A stop at Spa changes tyres and takes the web's time to the step |
| [x] | **8.5** Damage (`car-damage.ts`): what hits break, what that costs on the road, its smoke, warnings and repair, and the setting | M | The same hits break the same parts as in the web |
| [x] | **8.6** Many cars in the picture (`opponent-instanced-pool.ts`, `car-lod.ts`, `visible-cars.ts`): each with its wheels, livery, driver, lamps, shadow and spray, plainer far away; in the mirrors and reflections; Auto for the HUD's mirror | L | Twenty cars at Spa on High at a known cost, without late frames |
| [x] | **8.7** Cars against cars: contact (`track-evolution.ts`' solver) and the air behind a car (`aero-wake.ts`) | M | Made-up collisions and tows are the web's to the last bit |
| [x] | **8.8** One computer driver: its pace, tuning and learning (`ai-car-control.ts`, `ai-mpc.ts`, `ai-tuning.ts`, `ai-learning.ts`), and a field of them on an empty road, with their plans made beside the simulation | L | A field without traffic drives the web's laps to the last bit |
| [x] | **8.9** Traffic: following, passing, giving room, defending, hazards (`planTraffic`, `ai-racecraft.ts`), getting unstuck, and the skill levels | L | Whole races of the field alone are the web's to the last bit |
| [x] | **8.10** The race: setting it up, grid, laps or time, order and gaps, the flag, classification (`race-setup.ts`, `race-session.ts`, `race-order.ts`), several drivers' laps timed | L | A race from the title screen to its result, the player in it |
| [x] | **8.11** The start: the circuit's lights, standing and rolling, the manual one with clutch and jump starts (`race-start.ts`) | M | Lights, reactions and penalties as in the web |
| [x] | **8.12** The race on the screen: positions, gaps, messages, results, how many cars are shown (Settings), "Low fuel", the racing pause menu | L | A whole race can be followed on the HUD, with a pad too |
| [x] | **8.13** Race control: track limits in a race, contacts judged, penalties and warnings (`track-limits.ts`, `race-incidents.ts`, `penalty-ledger.ts`), how strict it is | M | Made-up incidents get the web's calls |
| [x] | **8.14** Flags: yellow, blue and the virtual safety car (`blue-flags.ts`, `yellow-passes.ts`, `vsc.ts`), on the HUD, at the marshals' posts and on the cars' panels (`flag-panels.ts`) | M | A stopped car brings them out and they go in again |
| [x] | **8.15** What changes during a race: fuel for it (`race-fuel.ts`), rubber and marbles on the road (`track-evolution.ts`), own forecasts, how strict tyres and rain are | M | A long race's road and fuel are the web's to the last bit |
| [x] | **8.16** The computer drivers' stops (`ai-pit.ts`): required ones, for worn tyres, damage and weather | M | A race with rain in it: the field stops as the web's does |
| [x] | **8.17** Qualifying (`qualifying.ts`), its HUD and the grid from it | S | A session gives the web's grid |
| [x] | **8.18** The show around it: the cameras at start and finish (`start-orbit.ts`, `results-orbit.ts`), the full-screen podium and its row (`PodiumOverlay.tsx`); then the whole milestone's check: cost with a full grid, sanitizers | M | A race weekend from start to end, by a person |
| [x] | **8.19** Calibrating a wheel, its pedals, a clutch and a handbrake of any make (`WheelStep.tsx`, `device-input.ts`), and a check of the gamepad; asked for by the user on 2026-12-27, done before 8.14 | M | The axes found are the web's in made-up runs; an unknown wheel drives the car |

8.1, the driver's view (`sim/driver_seat`, `sim/driver_head`, `app/qml/SeatPanel.qml`):

- Settings › Display › Camera has the field of view, head movement ("Locked" by default, as in the web), the helmet camera
  and its strength, and the seat's two buttons. The camera key or button held for 0.45 s opens the seat's panel, a tap
  changes the view when it is let go; a gamepad's Y (△) now does both
- The seat is kept in the web's `cameraNudges` by the car's id, so a file from the web version keeps its seats for the
  cars that both have
- `DriveState::chassisG`, what an accelerometer in the car reads, is new for the helmet camera and compared with the web in
  every drive
- Left out: the hint about the seat on a car's first drive (`SeatPrompt`), with the other hints of a first drive

8.2, one's own keys and buttons (`content/bindings`, `input/button_actions`, `input/keys_down`, `input/input_capture`,
`input/free_look`, `app/control_bindings`, `app/key_codes`, `app/qml/settings/*Bindings.qml`):

- Keys go by their place on the keyboard (`KeyboardEvent.code`, from the scan code) and are called what this keyboard
  prints there, learnt as they are pressed (`desktop.keyNames`). `keys` and `padButtons` are the web's own fields, and
  the actions the port hasn't got yet keep theirs untouched, unseen in the settings
- The keys start as the web's: W, A, S and D drive, and the arrows are kept for the in-car menu (8.3), with a layout to
  drive on them instead. So the headlights are on U (they were on L, which will be the web's flying lap), M mutes, and
  the port's two overlays, the computer's use and the odometer, moved to F9 and F10 (`desktop.keys`)
- A gamepad starts with a layout of the port's own (the pedals on the right stick), beside the web's five
- A wheel's buttons and a handbrake lever are in `desktop.wheelButtons` and `desktop.wheelHandbrake`: SDL numbers them
  otherwise than a browser does, so the web's are left alone. Whatever is plugged in beside the wheel or without one
  (button boxes, shifters, handbrakes) counts too
- Beside a wheel a gamepad's buttons that don't drive the car (pause, view, HUD) still work; in the web none does
- A gamepad's button taken from another action says so, as keys do; in the web only the wheel's and the keys' say it
- Left out: the drawing of a gamepad with its actions on it (`PadMap`). Calibrating a wheel came with 8.19

8.3, the in-car menu and the car's extra switches (`input/mfd`, `input/extra_switches`, `content/tuner_presets`,
`content/car_extras`, `hud/mfd_sheets`, `app/mfd_model`, `app/qml/Mfd.qml`):

- Its rules, words, laps and tyres are compared with the web's (`mfd-reference.ts`, `mfd-sheets-reference.ts`, which runs
  the web's own components and reads their texts back), and its look with the web's pictures. A dial turned between two
  stops of a drive was compared already (the drive "the electronics dialled between stops")
- The tab and sheet last open are in the settings file (`desktop.mfdTab`, `desktop.mfdSheet`), and the four presets are
  the web's own field (`tunerPresets`)
- A car's doors, bonnet, boot and wings move by its mod's notes (`car-ext-animations.ts`; `car-extras-reference.ts`).
  Other than in the web, a wing that would move what a switch opens stays still: the Scirocco's mod has its bonnet, boot
  and sunroof as wings too, which in the web gape open as it drives
- Left out: Energy and Radar, which no car here or no style of the HUD here has; the drive modes; the wet road's own
  traction control in a preset (`presetWetTc`); the preset's name on a car's own dash (`presetNotice`)
- With the HUD off a preset's key still puts it on, but nothing says so: the notice is the HUD's here

8.4, the pit lane (`sim/pit_lane`, `sim/pit_stop`, `sim/pit_guide`, `sim/car_recovery`, `sim/pit_crew`, `sim/pit_plans`,
`render/pit_marks_look`, `hud/pit_sheets`, `app/qml/PitPill.qml`, `app/qml/RecoveryPrompt.qml`, the Pit tab in
`Mfd.qml`):

- Being in the lane, the stops, the way into the box, a car that can't go on and its tow, what is painted on the road and
  every word shown are compared with the web's, on the Test Pad with made-up pit lanes (`pit-stop-`, `pit-visit-`,
  `pit-marks-`, `pit-sheets-reference.ts`, and eight drives of `driven-car-reference.ts` with one more). Whole visits are
  driven in the web's own order, 2 ms at a time, and match in every bit. `CIRCUIT= MODEL= pit-visit-reference.ts` does it
  for a circuit of one's own: at Spa five kinds of visit at three speeds each match to the step, a change of tyres
  among them
- A lap by the pit entry isn't judged until the car is in the lane or back on the track, and none through the lane counts
- New tyres from the crew are the setup's from then on, as a compound chosen in the Garage is. The three plans for a stop
  are in the settings file (`desktop.pitPlans`; the web keeps them in the browser)
- The tow (Home held for a second, or the prompt's own button) goes to the pit box, or to the back of the grid where there
  is no lane. On a gamepad or wheel without a button for it Restart held is the tow's, and tapped still restarts
- `--pits METRES` with `--player` starts that far before the box, called in, to try it
- Left out: damage and its repair, which came with 8.5; retiring, and stops that a race asks for, for the race's steps;
  the autopilot's own stops; the web's tables for its hosted circuits (limit lines and box strips by circuit id), and
  its fence between a circuit's layouts, which the port doesn't have

8.5, damage (`sim/car_damage`, `sim/flying_start`, `sim/own_pace`, `hud/damage_words`, `content/car_dents`,
`app/qml/DamagePanel.qml`, `app/qml/DamageAlert.qml`, `app/qml/CarFromAbove.qml`; the crew has it, in `sim/pit_crew`):

- Settings, Driving, Practice damage: Off (as the web begins), Reduced or Full. Against a barrier the bodywork, the
  suspension and the tyres break, and cost downforce, drag, grip and a straight wheel. The crew repairs it in the box, as
  the Pit tab says, and so do a tow, a new run and switching it off. A car that is out begins a flying lap after 1.5 s,
  repaired
- What each hit breaks, what that does to the car, its alerts and every word of them are the web's to the last bit on
  260 made-up cars (`car-damage-reference.ts`), and so are whole visits with hits, repairs, tows and a wreck
  (`pit-visit-reference.ts`)
- The flying start is the web's too: its place before the last corners, clear of barriers and off the grass, and its
  speed, for which the car's own pace round the lap is worked out (`own-pace.ts`; `flying-start-reference.ts`, on 348
  made-up circuits). The three cars' files carry how hard they speed up for it (`accelG`); a converted car's pace is
  its base's
- The HUD has the car from above with what is broken under the map, and says at the top centre what has just broken.
  A mod's bonnet or tail bends (the Skyline's and the Scirocco's bonnets) and its engine smokes
  (`car-dents-`, `car-fumes-reference.ts`). A bent bonnet leans to one side, not up at its front: the web turns it about
  the car's length
- `--crash front,14` with `--player` or `--autopilot` starts with the car broken by such a hit (m/s), to look at it
- Left out: hits against other cars, their damage and "Car out", for the race's steps (8.8 on: `CarDamage` already takes
  them); damage on the dashes of LibreCorsa's own cars and in the other HUD layouts; what of a mod's body shakes with the
  engine (exhausts, bonnets, bumpers) and its seat belts; the web's key and menu item for starting a flying lap at any
  time (L), which no step had planned

8.6, many cars in the picture (`render/car_field`, `render/model_parts`, `content/other_car`, `content/car_levels`,
`sim/visible_cars`, `app/other_cars`):

- What of a model is on the graphics card (`ModelParts`) is apart from how one car of it is drawn (`ModelView`), so all
  cars of a model share it, the player's too. `CarField` draws each part once for all the cars that show it in the same
  paint; the shaders are the player's car's, compiled a second time (`FIELD`). They are in the scene, the sun's shadows,
  what the player's car reflects, and the mirrors
- Each has its livery, wheels that turn and blur, driver, lamps with their glare and their streaks on a wet road, dirt and
  rain, a shadow on the ground, a body that leans, hot brakes and spray. Within 18 m of the player's its tyres are laid
  on the road. What each is told is compared with the web's `poseOpponent` (`other-car-reference.ts`), and which cars are
  drawn (all on High, else the 12 nearest) with its `selectVisibleCars` (`visible-cars-reference.ts`)
- From 48 m away (12 m on Low) a car has the web's fewer triangles, made with the same library when it is loaded: the same
  ones to the last (`car-levels-reference.ts`). Models whose triangles share no corners hardly get plainer that way, so
  they are done again across their seams. Shorter than 62 pixels (95 on Medium and Low), a car is some 5,000 to 13,000
  triangles. Other than in the web, that isn't one mesh in a few colours but the same parts, plainer, and it is switched
  at once, not faded
- The shadows are always the plainer car's: the picture is the same, and it saves 0.7 ms
- Twenty cars at Spa on High at 1920x1080, on the RX 6600: 7.3 ms of the card's time a frame with the autopilot driving,
  counted for its full clock (2500 MHz), 4.9 without them, and 0.5 ms more of the processor's; with six models at once 7.7.
  It held 60 frames/s, and after the first second, which is slow without them too, no frame took the card over 15.8 ms at
  the lower clock it chose. Standing, on Medium 4.6 ms (2.6 without them), and on Low 2.2
- `--field 20` puts that many about the player's car, `--field 20,ID,ID` takes listed models. Since 8.8 the computer
  drives them in a drive. Auto for the HUD's mirror has it on while others are about
- Left out: the other cars' headlights on the road (`opponent-beams.ts`); their own dashes, which are dark; ghosts
  (milestone 9) and a name over a car (online)

8.7, cars against cars (`sim/car_wake`, `sim/car_contact`, `sim/cars_together`):

- `CarsTogether` gives each car the air it drives in before a step, and parts those that touch after it. Behind another car
  there is less drag (a fifth less close behind it), less downforce, most of all at the front, and on a wet road spray,
  which cools the brakes
- Cars touch as boxes around their outlines, with their own weight. A graze turns a car little, a hit as far as it is off
  the middle. It is told where each was hit and how hard, for the damage (`CarDamage` takes it), how far its driver was
  knocked, and where both were on the road when they first touched, for race control (8.13)
- Compared with the web's to the last bit (`cars-together-reference.ts`): 500 made-up wakes, 700 contacts, and ten drives of
  two to four cars on the Test Pad, which tow, brake, lean on, spin and run into each other, in the dry and in heavy
  rain, by script and by autopilot. In those the web's own field parts the cars
- In the program since 8.8
- `contact-guard.ts` went to milestone 11: only rooms online use it

8.8, the computer's drivers (`sim/computer_drivers`, `sim/driver_hands`, `sim/driver_tuning`, `sim/section_learning`,
`sim/dice`, `sim/traffic`):

- A driver has the car's own autopilot find the way, and gives it a pace: from the driver's skill, the lap's form, the tyres'
  warmth, the water, the damage and the air behind other cars. Now and then it brakes too late,
  misses an apex or slides out of a corner; after a knock its hands may lose the car. It learns each corner from the laps before
- Its car is simpler where the web's is: lighter steps of the physics, an automatic gearbox that kicks down. It chooses its
  tyres by the water, takes damage from barriers, retires, waits for the marshals, and is taken away when it is out
- 43 races of the field in the web's own code (`computer-drivers-reference.ts`) are the same here to the last bit: one car
  to several, on the Test Pad and on a made-up model's ground, at 30, 60 and 500 frames/s, dry, in rain that comes and
  goes, after hits and wrecks. The web's chance is ported too, so the same seed makes the same race
- In the program the cars of `--field` now drive, all round the lap (`--field-apart 12`: in a bunch before the player), on
  the simulation's thread after each step of the player's car. They share the player's weather and sweep the road dry; the
  player feels the air behind them and their touch, and sees their spray in the rain around, on the windscreen and in the
  wipers' pace. A restart starts them anew
- Twenty cars at Spa take 0.34 ms of each 2 ms step, the player's alone 0.03. Putting them on the road, at the start and
  at each restart, took 0.55 s on a busy computer
- Each drives as if it were alone on the road (until 8.9)
- Left out: the web's plans of a whole lap's driving (`aiPlan`, `ai-mpc.ts`). Only some of its hosted cars have one, and no
  car that runs here reaches that code. So no plans had to be made beside the simulation
- Later steps: flags and the safety car (8.14), stops (8.16), a rolling formation (8.11). A race whose leader starts past
  half the lap is a rolling start in the web, so the made-up ones don't

8.9, traffic (`sim/racecraft`, `sim/traffic_plan`, and the field in `sim/computer_drivers`):

- Each driver looks at the cars around in every step: it follows without running into the one ahead, uses its tow, passes
  where the pass can work before the corner, backs off otherwise, goes wide to cut back under a car that holds the inside,
  covers the inside once, leaves room to a car beside it, lets by who laps it, and goes round what stands on the road. It
  looks a second and a half ahead for where its way and another's would meet
- The skill now also says how careful a driver is and how hard it covers, each car's data how its drivers race
  (`racecraft` in its tables). Under pressure from behind a driver makes errors: a wheel locked, an apex missed, a slide on
  the way out. Accidents make everybody more careful for some minutes
- Cars that touch are knocked and damaged, the player's too (with Practice damage on), and a startled driver takes a moment
  to react. The marshals put a stuck car down where there is room
- The player counts as a car like the others, but one that nobody can read: they leave it more room. On autopilot its car
  keeps behind others and makes room, and doesn't pass, as in the web
- 64 races in the web's own code are the same here to the last bit, all with traffic now: bunches of up to eight, off the
  grid, at any skill, slow cars among fast ones, leaders lapping others, a narrow road, rain, cars that stand or spin in the
  way, and a player who drives, stops, or lets the autopilot drive. 18 rules are compared one by one on 20,000 numbers by
  chance each
- Two ways of the web's are kept as they are. When two of the computer's cars touch, the first one's startled driver holds
  on to the *second* one's wheel and pedals (one buffer serves both). And where a car stands in the middle of the road, two
  that come up to it together can each wait for the other for good. Both are for upstream
- A bunch of twelve goes through the Test Pad's first corners in a line. Twenty cars at Spa take 0.43 ms of each 2 ms step
- Left out: what only cars with a drive plan do (side lanes, the local planner, hybrid boost), which none here has. Not
  here yet: judging blue flags, yellow flags and the safety car (8.14); the way to the pits came with 8.16

8.10, the race (`sim/race`, `sim/race_order`, `sim/race_timing`, `sim/lap_clock`, `sim/race_setup`, `app/race_model`):

- "Race AI" on the title screen: over 1 to 50 laps or 10 to 60 minutes, against 1 to 11 others in the player's own car,
  from the back, the middle, the front or anywhere, against a grid by pace, by a made-up qualifying or with the fastest
  last, clean to hard, with its own damage setting. "Show grid" has who stands where. The settings are read as the web
  reads them (2,500 made-up files)
- The race waits for its cars to load, then five red lights and off. Afterwards the car drives itself round, or to a
  stop where it can't. Pause › Restart race is the same race again, from the same grid
- Every driver's laps are timed. The order goes by the distance driven, then by the flag; the gaps by when the first car
  was where this one is. A race over a time ends a lap after the leader's next time over the line. The result closes
  once all are in, or some time after the leader
- 16 whole races are the web's to the last bit, with all that a race says of itself every quarter of a second: over laps
  and over time, a player who drives, lets the autopilot drive, is lapped, or goes out
- Qualifying came with 8.17. Other models among the opponents have only `--field`

8.11, the start (`sim/race_start`, `sim/flying_start`, `hud/start_board`, `render/start_lamps_look`, `qml/StartLights.qml`,
`qml/LaunchCue.qml`):

- Standing: five pairs of lights at the top of the screen and the circuit's own lamps, "Lights out", and the time that the
  player took to answer them
- By the clutch (Launch: Manual, without the automatic gearbox): the car stands in first with its engine running, and the
  player holds clutch and revs, each shown until it is right. Moving too soon costs 5 s, driving off or gaining a place 10
- Rolling: the field comes round in two lines at the pit lane's speed, with a board for the speed to hold, 3, 2, 1 with a
  tone each, and "Green flag". Too fast costs 5 or 10 s. The player's own limiter or the autopilot holds the speed
- The circuit's lamps: where a converted circuit has some by Assetto Corsa's names (Spa, Laguna Seca, Monza, Imola), those;
  else five of the web's on the gantry or on our bridge. On a circuit with neither they hang in the air, as in the web, but
  only while a race waits for them
- 27 more whole races are the web's to the last bit (rolling, by the clutch, too soon, asleep, in rain, the player wandering
  across the road), and the places and the speed of a rolling start on 300 made-up circuits
- Left out: the web's tips before the lights, which only a countdown shows

8.12, the race on the screen (`hud/race_feed`, `hud/race_tables`, `app/race_model`, `app/race_drivers`, `qml/race/`):

- The order window at the top left: the lap, the flag, the leader and the cars round the player, with the gaps (to the player
  or to the leader: Settings › Display › HUD), how each moves, tyres and last laps. The map has every car by its place
- "Final lap" as the leader starts it, and cards for a new leader, a fastest lap, a stop, a retirement and the winner; the
  battle for a place with what becomes of it. While the player drives only their own battles (Race event cards turns it off)
- The in-car menu's Relative (who is near, and by how much a lap that changes) and Standings, which up and down scroll
- The result two seconds after the flag, or after the podium (8.18): the table, the player's own race, and Restart
  race or Main menu, with keys, pad or mouse. Main menu isn't in the web's. A press in its first 0.7 s does nothing, and
  Esc still pauses
- Paused: the lap and the place, and Race settings, which count from the next start: Restart race then is "Apply & restart
  race". It asks first
- Settings › Driver has the player's three letters and colour, Display › Graphics how many cars are drawn. "Low fuel" knows
  how far the race still goes
- Checked against what the web's own screens write in made-up races, a state at a time (`race-feed-reference.ts`)
- Left out: the driver's name, which only online shows; the result's reveal, the last races and the replay (milestone 9);
  the card's halftone

8.13, race control (`sim/track_limits`, `sim/player_limits`, `sim/race_incidents`, `hud/race_control`,
`qml/race/ControlNotice.qml`):

- In a race a car off the track is judged once it is back: who gained by it has some seconds to give the time or the
  place back, or gets a point (one a time, or in quarters by how much it gained). So many points are 5 s, twice as many
  10 s, three times as many the end of the race. A course cut costs at least 10 s, a barrier the lap and a point. Alone,
  as before, the lap is gone at once
- Race panel › Rules: Auto (by the car's class), Open-wheel or Endurance, and Track limits On or Off. Off, only course
  cuts count
- Contacts of any two cars are looked into, and called after three seconds. It was a racing incident, or somebody ran
  into the other or moved across: that is a warning, 5 s where the other spun or was badly damaged, and 10 s where it is
  out. A driver who was called is more careful for a while. Too fast in the pit lane costs 5 s, once a visit. All of a
  car's penalties are in the order and the result
- At the top centre: that the car is off the track, what is to be given back and until when, each decision with how far
  it is to the next penalty, and race control's calls. The order window's foot counts, alone too, and so does the
  result. Settings › Display › HUD has them all or only the penalties
- Compared with the web's to the last bit (`track-limits-reference.ts`): 260 made-up drives of the limits, 90 races of
  incidents with their words, and the rest by itself. The whole races are now judged as the web's are, with six more in
  which the player runs into others and may break its car on them
- Other than in the web: a tow to behind the grid, where there is no pit lane, is no course cut. The web may add 10 s
  for it
- As in the web, what a first touch breaks doesn't count in what is made of that touch: the damage is told before the
  contact. For upstream
- Left out: the rules of online races, and flashbacks. Not here yet: passes under yellow and ignored blue flags (8.14);
  stops that a race asks for came with 8.16

8.14, flags (`sim/flags`, `sim/post_flags`, `content/flag_posts`, `render/flag_panels_look`, `hud/race_control`,
`qml/race/FlagNotice.qml`):

- Yellow from 350 m before a car that stands, crawls or lies beside the road to 40 m past it; double where it stands on
  the road or points the wrong way, or where two are in the way together. The computer's drivers lift, and nobody passes.
  Green again once the road is clear
- The virtual safety car, for a wreck or a double yellow that lasts: everybody at a share of their own pace, 60 m/s at
  most. The HUD's plate has the speed to hold and how much time is in hand. Too fast for too long costs 5 s, or 10 s as
  it goes in
- Who passes under yellow has 15 s to give the place back, or gets a penalty. Who is about to be lapped sees the blue
  flag and hears two tones: a warning after 6 s in the way, 5 s of penalty after 14 s. The computer's drivers make way too
- On the HUD: the flag in the order window's head, race control's calls, a chip while the player is in a flag's stretch
- At the marshals' posts: a mod circuit's own lights where it has some by Assetto Corsa's names, else a panel on a pole
  at each post, or every 250 m or so where it has none, as on all local circuits. The posts judge the cars by themselves,
  as in the web, so they may light a moment before or after race control's call. Also on the cars' own panels.
  `--flags yellow` (green, double, blue) lights one to look at
- The 113 whole races and twelve new ones (cars that stand, spin and are wrecked, a player who is lapped or never leaves
  the grid) are the web's to the last bit, and so are the posts on 158 made-up circuits, what they show in four drives,
  and the HUD's words
- As in the web, cars that stand behind one that never starts don't all find a way round: they are set back every few
  seconds, and the yellow flag comes and goes with them. For upstream
- Left out: the spotter's voice, the yellow banner of the GT3 dash and the SimHub outputs, which the port has none of; the
  hazard flag and the "lapped car ahead" chip of online races. The panels cast no shadow and aren't in the mirrors

8.15, what changes during a race (`sim/race_fuel`, `sim/road_rubber`, `sim/forecast`, `render/road_surface`,
`qml/conditions/ConditionsSheet.qml`):

- Race panel › Fuel use: each car starts with the fuel for the race and burns it. How much a lap takes is found by driving
  one on rails with a copy of the car, once a model. Where a race asks for more than a tank holds, nobody burns any, as in
  the web. An empty tank stops the car, "Out of fuel" says so, and the crew offers the tow
- The road gets rubber where tyres slide, and marbles beside the line; rain washes both off. The line darkens with it, and
  the road is warmer and holds better there. Every start of a race begins the weather and the rubber again, which it didn't
  before this step
- Conditions: a forecast of one's own, a sky and a time each, instead of the chosen weather; the road's grip at the start
  (green to saturated) and how fast it changes; and how strict tyres, their heat and rain are (Simulation realism, in
  Settings › Driving too), for every car
- Compared with the web's to the last bit: six more whole races with fuel (over laps and time, rolling, more than fits, too
  little, a second start), the fuel laps and loads by themselves, the weather with rubber, and the older races on the new road
- Left out: the groove meshes of converted circuits don't fade with the rubber (`setGrooveRubber`), and retiring from the
  prompt of an empty tank

8.16, the stops (`sim/pit_run`, `sim/tyre_calls`, `sim/race_stops`, `sim/driver_stops.cpp`):

- The others stop for new tyres when theirs are worn, for repairs, for the weather (rain tyres, and back to dry ones as
  the road dries), and as often as the race asks. They leave the road, keep to the limit, take turns at the boxes and
  come out when the road is clear. A race in rain with a dry spell sends them in as the web's does
- Race panel › Pit stops: none, 1 or 2 required. Some rules also ask for two dry compounds. The pill at the top and
  the Pit tab say what the player still owes; at the flag each missing stop costs 30 s, and so does a missing compound
- Compared with the web's to the last bit: 60 made-up runs through the lane by themselves, and fourteen whole races with
  stops (required, two compounds, over time, worn tyres, wrecks, repairs, changing weather, rain that dries, a restart
  with cars in the pits)
- Left out: qualifying tyres, which no car here has, and the stops of online races

8.17, qualifying (`sim/qualifying`, `hud/qualifying_words`, `qml/race/QualifyingClock.qml`, `QualifyingGrid.qml`):

- Race panel › Qualifying: 5, 10 or 15 minutes. The player drives alone, from a flying start and without damage; a pill
  at the top shows the time left and the best lap that counts. A clean lap under way when the time is up may be
  finished. The pause menu has "End qualifying". Laps driven by the autopilot don't count
- The others' laps come from one that the autopilot drives in the player's car model, out of sight and beside the
  session, and from each driver's pace; in the rain they are slower
- The grid then stands for 8 s with everybody's lap before the lights ("Race starts in"). Restarting the race keeps it
  and never qualifies anew; with other settings too, unless qualifying was turned off or the number of opponents
  changed: then the setup's grid counts. "Grid slot" and "AI grid" are hidden while it is on
- Compared with the web's to the last bit: 30 made-up sessions, the others' laps and the order, that usual lap for 3 cars
  on 2 circuits, the pill's and the grid's words, and five whole races after a qualifying (without a lap of one's own,
  by the clutch, rolling, when the usual lap was never finished)
- One difference: the web gives the usual lap up when it isn't done a moment after the session, and lines up by the
  setup; here the car waits those milliseconds until it is
- Left out: laps checked beforehand for the web's own circuits, the career's show of the grid, energy allowances, online

8.18, the show (`sim/show_cameras`, `sim/aerial_tour`, `sim/podium`, `hud/podium_board`, `content/standing_car`,
`app/race_show`, `qml/race/PodiumNames.qml`, `PodiumBoard.qml`):

- After the flag, once the first three are in: their cars side by side by the start for 6 s, then the podium over the
  circuit from the air for up to 30 s, with the first ten and the fastest lap, then the result. Any key, button or click
  goes on, and does nothing else. Who retired sees the result at once; if the first three take over 30 s, it comes too
- Settings › Display › HUD has "Full-screen podium" (off: only the cars) and "Start camera"
- The start's camera goes round the car while the grid that qualifying made stands, and gives the driver's view back before
  the lights. In the web only its GT-Like layout has it; here it is for the one layout there is, on by default. Without
  qualifying the lights come at once, and there is nothing to film
- Behind the result the car is seen from outside, driving itself round, and its sound is quieter
- The cars on the podium are only a picture: they drive on out of sight, so the race's end isn't changed
- Compared with the web's to the last bit: the cameras (with haze and narrow pictures), when each part comes and goes over
  made-up races, where the cars stand on level, banked and rippled ground, and the board's rows and words
- Left out: the career's show of the grid and its championship on the podium (milestone 9), the halftone on the cards
- The end of milestone 8, measured at Spa (1080p, High, the card held at 2500 MHz): alone 4.57 ms a frame, with the 11
  other cars of a full race 6.02, with 20 cars 6.47, 60 frames/s in each; the simulation took 40, 284 and 438 µs
  of every 2 ms step, and missed none. asan and tsan over all suites, races and drives found nothing; asan's self-test
  passes, and what it calls leaked starts in system libraries (Qt's hashing, the Vulkan driver, once Wayland's client)

8.19, calibration (`input/axis_calibration`, `app/control_bindings`, `qml/settings/WheelAxes.qml`, `AxisCalibrator.qml`,
`PadCheck.qml`, `PadCurves.qml`):

- Settings › Controls › Wheel: "Calibrate all" goes through steering, throttle and brake; the clutch and the handbrake
  have their own. At rest, Continue, move it, and it saves itself once a pedal is let go (or by Save). A live bar under
  each shows what the car gets. Esc or the Back button ends one
- The calibrator is compared with the web's own component, frame by frame, over 160 made-up runs
  (`axis-calibration-reference.ts`)
- Kept in `desktop.wheelSteer`, `wheelThrottle`, `wheelBrake`, `wheelClutch` and `wheelHandbrake`, by the device's USB
  numbers; the web's `wheel` is left alone, as SDL numbers axes otherwise than a browser. Each can be on another device
  (pedals with a plug of their own)
- The G29 still works without it: its known axes count until the player's own replace them, one by one, and again when
  the calibrated device isn't plugged in
- Linux tells an axis's place only once it moves: a pedal not heard of before is measured from where it comes back to,
  once it has stood still for 0.3 s
- Other than in the web: a gamepad's axes are never taken for a wheel's (its layout is known, and one on the desk is
  easily knocked). A calibrated clutch is the player's at once, not from half way. Wheels that SDL also offers as
  gamepads are read as wheels
- Settings › Controls › Controller has the web's "Input check", and in Advanced the stick's curve with a live dot
- Left out: the web's table of other known wheels and its guess of axis 0 for unknown ones, its notice about a wheel in
  start-up mode, the steering lock for each car, and an axis used as a button

Other cars' sound comes with milestone 10, except for the engine of those near by if a silent field proves too odd.

### The HUD

Asked for by the user on 2026-12-27, after comparing with the web at `0c8c1a1db`. The web has 16 layouts to choose from (and one for
phones) and 19 rows under Settings › Display › HUD, beside the layout's picker, its editor and three layouts' own options.
The port had one layout, Blade, without all its cells, and 7 of the rows: virtual mirror, race event cards, notice size, race
messages, tower gaps, map, MFD auto-fold. What helps with any layout comes first, then the picker, then the layouts.

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [x] | **H.1** Blade whole (`BladeHud.tsx`): the tyres' cell (compound, wear, puncture, the four temperatures), fuel, the electronics (TC, ABS, brake bias, engine map, lit while they cut), and the three sectors under the lap times | M | Texts, tones and marks are the web's over made-up cars and laps; side by side with its picture |
| [x] | **H.2** The driver's inputs, bottom left: the trace of throttle, brake and steering with the pedal bars, or a wheel's force meter with its clipping. Rows: Size (75 to 150 %), Delta bar, Input trace, Frame rate counter; Shift beep in Sound | M | Each row does what it does in the web, at every size; the force meter tried with made-up forces, on the real wheel only with the user |
| [x] | **H.3** The cars about: the gaps to those ahead and behind (`SplitGaps`), the proximity radar, names over the cars (`OverheadNameplates`), a row for each | M | Seen in a race; the same field gives the web's gaps, blips and names |
| [x] | **H.4** The lap's summary after each lap (`LapSummary.tsx`: sectors, corner speeds, theoretical best) and the suspension and aero telemetry (`F12026ChannelsPanel.tsx`), with their rows; the small notices still missing: the view's name, "HUD off", the car driven by the autopilot, the call for other tyres (`player-tyre-call.ts`) | L | A recorded drive's laps give the web's cards |
| [x] | **H.5** Choosing the layout (`HudLayoutPicker.tsx`): a picture of each, in Settings and in the pause menu, which gets its Quick settings tab (`QuickSettings.tsx`); a layout as a part of its own with its clearances for notices and the in-car menu; the first two others, Minimal and Trackside | L | Changing it while driving keeps the laps and the notices clear of it; with a pad too |
| [x] | **H.6** The layout's editor (`HudEditor.tsx`, `hud-parts.ts`): the nine groups of a layout moved, resized (50 to 200 %) and hidden, kept for each layout, and put back | M | With mouse, keys and pad; a layout saved by the web reads the same |
| [x] | **H.7** The game's other own layouts: Racing line, Endurance, Pit wall | L | Side by side with the web's pictures, in practice and in a race |
| [x] | **H.8** GT-Like, F1-Like and ACC-Like, the first and last with their own options (`gt-like-hud.ts`, `gt-sim-hud.ts`; the first's Start camera came with 8.18, for any layout) | L | The same |
| [x] | **H.9** After other projects, part 1: TinyPedal with its options, irDashies, RaceVision, H2H; their credits in the picker and their licences in the notices that ship with the program | L | The same, and the package holds the notices |
| [x] | **H.10** Part 2: Retro, Blocks, Grand Prix, with theirs | L | The same |

The rest of the web's HUD belongs to other milestones: the full-screen podium and its row came with 8.18, the
career's pre-race show and its row, the replay's bar and HUD, and the lap telemetry's page (9), the lap board and its row, which
is the online leaderboard, and the players' list (11). Not planned: the phones' HUD and touch controls; the energy cell, DRS beeps and
the F1 wheel's screen, until a car here has them.

H.1, Blade whole (`hud/blade`, `app/hud_model`, `qml/Hud.qml`):

- The tyres' set, what is left of it, each one's temperature in the colour of its window, or the puncture's mark; the
  fuel, the laps that it lasts, and in a race how many of them are past the flag; TC, ABS, brake bias and engine map, an
  aid's name lit while it works; three sectors under the lap times, filling as the car runs through them
- In a race the best lap and sectors count against everybody's, as in the web
- 10,000 made-up cars and laps through the web's own Blade give the same texts, tones and colours (`hud-reference.ts`);
  its picture beside ours differs by the rev bar alone: a mod car's here goes by its own rev lights, in the web by those of
  the car that it was made on

#### H.2, what it built

- Bottom left (`hud/input_trace`, `InputsPlate` in `Hud.qml`): six seconds of throttle, brake and steering, the pedals'
  position dashed where an aid holds them back, the stretches under traction control and ABS marked, the two pedal bars, and
  the angle of the front wheels. With a wheel that pushes back, its meter in that place (`sim/force_meter`): the force, the
  peak, "Clipping", and after ten seconds of driving a better strength for this car, taken with a click; both with Input trace on
- A car can have its own strength and minimum force (`wheel.ffbPerCar`), in the web's file format. Settings has two rows
  for it, one for the chosen car and one that clears them all; the web lists each car instead
- Rows: Size, Delta bar, Input trace, Frame rate counter (Display, HUD), Shift beep (Audio)
- Checked: the web's component on a pretend canvas draws the same lines, and its force feedback given made-up forces reads
  the same on the meter, to the last bit (`input-trace-reference.ts`, `ffb-reference.ts`); pictures beside the web's; a
  pretend wheel (`uinput`) driven in the program
- Other than in the web: the trace stands still while the car waits; the meter hears the strongest of 16 ms of force, not
  one in 16; the HUD doesn't also grow by itself on screens past 2200 x 1300, as Size does that

#### H.3, what it built

- `hud/cars_about`, drawn by `Hud.qml` and `app/radar_item`: under the map, the cars before and behind in a race's order
  with the gap and how it moved in four seconds; under the horizon, the radar, which fades in when a car is close outside
  the driver's own view and warns on the side where one is beside, yellow, then red; over the other cars, their names with
  the place in the race (the first three as medals) and "FL" for the fastest lap, twelve at most, none over another
- Rows, on by default as in the web: Proximity radar, Player nameplates, Split gaps
- 20,000 made-up fields through the web's own `evaluateRadar`, `OverheadNameplateProjector` and `SplitGaps` give the same
  cars, arcs, places and words (`cars-about-reference.ts`); seen in a race of ten
- Other than in the web: H hides the names too. Names of players online and their badges come with milestone 11

#### H.4, what it built

- `sim/lap_recorder` sums up each lap in practice (sectors, speeds, share of full throttle and braking, the lowest speed
  through each corner against the best before) and `hud/lap_card` words it; `LapSummary.qml` shows a line at the bottom
  right for six seconds, and all of it on a click. Esc folds the card before it pauses. Row: Lap summary, on by default
- `hud/suspension_card` and `SuspensionPlate.qml`: slip, travel left and grip of each wheel, ride height, aero balance,
  diff lock and the aids at work, under the in-car menu. Row: Suspension & aero telemetry, off by default
- Notices: the view changed to, "HUD off" with the key that brings it back, the autopilot and how to take over, and the
  tyres that the road asks for (`hud/tyre_advice`; never for a car with one tyre only)
- 6,000 made-up laps, readings and changes of the weather through the web's own components give the same numbers and
  words (`lap-card-reference.ts`)
- Other than in the web: the lap's number is the one that the HUD shows, and the best is this session's (no lap is kept
  yet). Left out: posting a lap online and its ghost (milestones 9, 11), the moving wing's row, and the web's fitting of
  the right tyres by itself when the conditions are chosen

#### H.5, what it built

- A layout is a part of its own: `qml/hud/HudLayout.qml` is what each is given (the readings, the race, the settings) and
  what it says of itself (how much of the bottom and top it has, where the gaps and the in-car menu go), so `Hud.qml`
  keeps only what is the same over all of them. Blade is `BladeLayout.qml`, unchanged to look at
- **Trackside** and **Minimal** (`bare`), and `hud/layout_parts` for what they show: the session's strip with its flag,
  the cars near on the road, tyres with pressures and brakes, rev lights, the dial. 12,000 made-up cars and races give the
  web's own words and colours (`layouts-reference.ts`)
- Choosing: pictures on Settings › Display › HUD (`HudLayoutPicker.qml`; the web's drawings, by
  `tools/export-hud-previews.ts`), and a list in the pause. `hud.preset` keeps the web's names; a layout that isn't here
  yet stays saved and shows as Blade
- **Quick settings**: from the pause menu, Settings opens on a first page with what a driver changes in a drive (view,
  mirror, racing line, layout, autopilot, the device's strength or feel, volume, graphics, full screen), each card with a
  way to its whole page. In the web it is a tab of the pause menu
- Other than in the web: the circuit's map keeps the numbers on its dots in Trackside; text has a dark outline instead of
  a soft halo. Left out: the battery and moving wing of the dial (no car here has them), and of Quick settings what isn't
  here: free and TV cameras, music, spotter, vibration, mouse and touch

#### H.6, what it built

- **Edit layout** (Settings › Display › HUD, in a drive): the drive's own HUD with a frame round each group. Dragged a
  group moves, and stays on the screen; its handle or the mouse wheel resizes it from 50 to 200 %; it can be hidden, and
  put back alone or with the whole layout. The bar with its name and buttons keeps off the frames. Done and Esc keep,
  Cancel drops
- With the keys or a pad, which the web doesn't have: Enter or A takes a frame up, the arrows move it, Q / E or LB / RB
  resize it, Y hides it, Delete or X puts it back
- `content/hud_parts` has the rules and the saved form (`hud.parts`, the web's, kept for each layout; a layout saved by
  the web reads the same), `app/hud_editor_model` the copy that is edited, and `qml/hud/PartMove.qml` moves a panel: the
  last of its `transform`, in every layout. 3,000 made-up drags, handles and places of the bar give the web's own numbers
  (`hud-parts-reference.ts`), and the settings' comparison has the saved parts
- Other than in the web: it opens in a drive only, from the pause (there also from the title screen); the radar shows
  while it is placed, with no car near. Left out: the touch controls' part of it

#### H.7, what it built

- **Racing line**: the cars near on the road with their gaps and how these change, a delta bar with the lap it leads to,
  the lap's time, the circuit, one cluster at the bottom, a round radar for cars alongside, and a plate of four pages
  (Tyres, Fuel, Car, and in a race Order). **Endurance**: the whole order with last laps, the times, the conditions, a
  round rev counter, the car from above, the fuel to the flag, and three pages (Tyres, Relative, Laps). **Pit wall**:
  tables only: sectors, cars before and behind, the cars near, the delta bar, a call for a car beside, and five pages
  (Order or Laps, Fuel, Tyres, Car, Damage). The pages change with the mouse; the first two layouts remember theirs
- What they read is worked out once for all (`hud/field_rows`, `hud/run_book`, `app/hud_tables`: the model's `tables`), so
  the layouts to come take it from there. 1,500 made-up races, tanks, tyres, sectors and laps print the same words as the
  web's own components do (`tools/tables-reference.ts` draws them and reads the page). The map has its three sectors' paths
- Other than in the web: a car's three letters stand where the web has the driver's name (the computer's drivers have no
  other name here); Pit wall's weather is a plate of its own at the top right; Endurance's conditions have no wind. Left
  out, as no car here has them: the battery, boost, the moving wing, the differential set from the seat

#### H.8, what it built

- **GT-Like**: the order with bars and arrows that say which way each gap goes, a lap timer at the top centre, the session,
  the circuit with its pit lane and the last laps at the right, tyres and damage at the left, and instruments with the
  aids' lamps over them (rev lights, or a round rev counter where the car's own is round). It says who was passed, how the
  pit stop goes, which gear the next corner wants and, if asked, when to brake; arcs at the sides show a car in the blind
  spot; the start's lights are a ring; sectors, laps and the start have tones. A radar sheet for the in-car menu.
  **F1-Like**: five cars of the order, the sectors' card, two round dials with the gear between, the car from above.
  **ACC-Like**: the lap's timing, the cars near on the road or the order (`'` changes it), one line that queues all race
  control says, a radar with zones, tyres by strips, a cluster. GT-Like and ACC-Like have a switch for each part (Settings ›
  Display › HUD, 30 rows), and ACC-Like shrinks as the web's does where its parts would meet
- What they work out is in `hud/gt_like` and `hud/acc_like`, put together for the layouts by `app/hud_games` (the model's
  `games`), and compared with the web's own code to the last bit (`tools/game-layouts-reference.ts`)
- Other than in the web: a silhouette stands where GT-Like's card has the passed car's picture; GT-Like and ACC-Like share
  one pit panel; ACC-Like's lists have no driver names. Left out: what only online races have (the connection's meter,
  "Lapped car ahead": milestone 11), and what no car here has (battery, overtake, moving wing)

#### H.9, what it built

- **TinyPedal** (28 rows in Settings: a switch for each part, which race list, how large the radar), **irDashies**,
  **RaceVision** and **Head to Head**, each a part of its own in `app/qml/hud`, with its project, author and licence at the
  file's head. The picker has them apart under "Third-party", with the author, the licence and a link to the source under
  each picture; `THIRD_PARTY_NOTICES.md`, which every package already carries, names the port's files too
- What they work out is in `hud/tiny_pedal` and `hud/third_party`, put together by `app/hud_others` (the model's `others`),
  and compared with the web's own code to the last bit (`tools/third-party-reference.ts`: colours, revs, fuel, flags, lists,
  neighbours, texts, the bars for a car alongside). The physics now also tell the ride heights and each wheel's brake
- Other than in the web: codes stand where it has drivers' names. TinyPedal's pit estimate shows the longer of tyres and repair. Head to
  Head's face (Courier New) is the system's, or what it puts in its place. Left out: battery, electric motor and moving wing
  (no car here has them) and "lights off by hand"

#### H.10, what it built

- **Retro** (a round dial, the cars near, a delta strip), **Blocks** (the whole order, sectors with a flag under them, inputs,
  tyres by strips) and **Grand Prix** (six lines of the order, two round dials, tyre wear), in the picker with their
  credits and in `THIRD_PARTY_NOTICES.md`. With them all sixteen of the web's layouts are here
- What they work out is in `hud/race_screens`, compared with the web's own code to the last bit (the same tool as H.9's)
- Other than in the web: Grand Prix has only its face for a closed car (its cluster round an open car's halo waits for such
  a car) and so a picture of its own in the picker, not its card of driving aids, as the in-car menu always stands there, and says
  OUT for a car that is out; codes stand for drivers' names; no battery or moving wing
- "Hold throttle for lights out" now keeps above the layout's instruments in a small window
- Found on the way, there since 8.12: the program could end as a race began (`96993610b`)

### Assetto Corsa's cars as Assetto Corsa drives them

Asked for by the user (2026-12-27): an imported Porsche 911 GT3 RS spun in nearly every corner. The port drove it as the
web does, to the last bit; what was missing were systems that the importer dropped without a word. From A.2 on an
imported car can drive otherwise than in the web; the game's own cars, and mods without a `desktop` part, stay the web's.

- [x] **A.1 The car's own traction control and ABS.** Upstream's newer importer already had it; brought over.
- [x] **A.2 The systems the web has no physics for.** `scripts/cars/ac-desktop-systems.ts` writes them to `desktop` in
  `physics.json`, which the web passes over: static toe, the brake on a spinning wheel (`[EDL]`; the physics had it
  already), and four controllers, worked out in `sim/car_control`: the differential's lock, the brakes' share, the rear
  wheels' steering, and the brake that turns the car. Tests: `own_systems_test.cpp`, whose "handling probe" brakes and
  floors a car in 24 corners. Spins under braking of 12, Semi-pro: Porsche 10 -> 0, Lotus 8 -> 4, SLS, GT-R and Audi 0.
  Left out: moving wings (SLS, Audi), wings by angle and height, active roll bars.
- [x] **A.3 A garage of its own for each imported car** (`CarData::garageKey`, "mod:PACKAGE/CAR"; the web keeps one for all
  cars on a base, so a setup made for one went on the others). What was saved under the base's name stays in the file, for
  the base. A shared setup still names the base, as the web's does. And the car's own traction control on Semi-pro too,
  where its base has less.
- [x] **A.4 Spins at full throttle.** Nothing in the physics to mend: the trial held the steering still while the car sped up
  from 100 to 126 km/h, past what its tyres hold, and nobody caught the slide. With a driver who eases the steering and
  countersteers (`LCD_HANDLING_DRIVER=catches`), spins of 12 with the car's own traction control: Porsche 1, SLS 0, Lotus 0,
  GT-R 0; without it Porsche 2, SLS 3. The Porsche's last one is full power in second gear at 0.9 g, which takes more grip
  than its rear tyres have. Tried without gain: a race car's faster traction control, one that watches for a slide,
  deeper cuts, a slower gear change, and each of the car's systems taken away in turn.
- [x] **A.5 The user's cars imported anew** (Porsche 911 GT3 RS, SLS, Exige S, GT-R Nismo): the models, liveries and sounds
  came out the same, only the physics changed. Each drives itself round Spa as before. Not driven by a person yet.

### The Mods panel

Asked for by the user on 2026-12-29, outside the milestones, and done. First the web's `ModsPanel` on the title screen's
rail: it lists the packages, switches them on and off, imports a .zip or a folder (the web's checks, compared with its own
code by `tools/mod-store-reference.ts`), removes them, opens their folder and starts the program again. Files are chosen on
a list of our own (`PackageShelf.qml`), which works with a pad and needs no system dialog in the packages.

Then made anew the same day, as the user asked, in two pages:

- **Import**: a .zip, a folder, or another game's cars and circuits (Assetto Corsa and Speed Dreams, and circuits from
  Blender), and the mods folder, which can be opened and changed (`desktop.modFolder`).
- **Installed**: the packages with their pictures, by kind, to switch off or remove.

The converter is upstream's own import tools, bundled so that no npm is needed (`converter/bundle.mjs`), and run in programs
apart (`app/converter`). The player needs only a Python: `converter/prepare.py` fetches uv with it, and with that the Python
the tools are written for, their packages, and Node.js, which comes as a Python package. Two variables tell the tools they
run here: `LIBRECORSA_PYTHON` (used as it is, in uv's place) and `LIBRECORSA_BASES` (cars are put only on the vehicle models
this version drives, and a hybrid's electric motors are left out, with a warning).

Left out: the catalogue (packages offered for download), .7z and .rar archives, "Test", and starting with every mod off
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

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [x] | **9.1** Laps kept: the recording that `sim/lap_recorder` left out (`lap-recorder.ts`, `lap-types.ts`), the best lap for each circuit, car and kind of lap (aids, realism, wet or dry) and the last one, in files of our own beside the settings (`ghost-store.ts`, `ghost-summaries.ts`), and the check of a lap that comes from a file (`lap-plausibility.ts`). The delta then starts from the kept best, not only the session's | L | Recordings equal the web's to the last bit; a best lap is there after a restart; damaged files are refused |
| [x] | **9.2** The ghost: the best lap's car, see-through, driving along (`visual-fx.ts`, `ghost-align.ts`: moved onto a circuit imported anew, faded near the player's car), its setting, and laps written to and read from the web's own `.json` files | M | The ghost is where the web's is at every moment; a lap goes from the web version to here and back |
| [x] | **9.3** The player's times and races: best laps in the circuit browser and on the title screen, the last races and the driver's totals by car and circuit (`race-history.ts`, `driver-stats.ts`), and their part of the result page left out of 8.12. `RacesCard.tsx` turned out to be the list of races online: milestone 11. Unlike the web, another mod car's best lap is shown too, by the car's name: here nearly every car is a mod | M | A race and a few laps show up in each of them, after a restart too |
| [x] | **9.4** The lap telemetry page (`lap-analysis.ts`, `LapTelemetryView.tsx`): speed, pedals, gear and steering of two laps over the distance, the line on the map, and what it says about each corner. Opened from the lap's card, the pause menu and the title screen; besides the best and the last lap, the last 20 driven here since the circuit was loaded, a race's too. Unlike the web, left and right on the keys or a pad go along the lap, and the lines take the whole width | L | The figures and remarks are the web's to the last bit; the page looks like it, with a pad too |
| [ ] | **9.5** Telemetry over UDP for dashboards, SimHub and motion rigs (`telemetry-out.ts`), 60 a second in the web's format, sent by the program itself without a bridge; off until switched on, to this computer or one in the home network | S | The packets equal the web's for the same drive; a small listener gets them |
| [ ] | **9.6** The cameras beside the track (`TracksideBroadcastDirector` in `camera-rig.ts`) and the free camera (`free-camera.ts`, F7), left out of 7.8, with their keys and buttons | M | The same car is filmed by the same camera from the same place as in the web |
| [x] | **9.7** The replay itself: the last 20 minutes of every car recorded (`replay-buffer.ts`, `replay-record.ts`) and played back at any speed, forwards and backwards, in practice and in a race up to the player's flag, with wheels, lamps, exhaust and sound, while the drive waits. As in the web the replayed car lays no marks and its tyres don't smoke. `--replay SECONDS[,SPEED]` opens it by itself | L | The played positions are the web's to the last bit; recording 20 cars costs no late frames, at a known use of memory (35 MB for 20 others and 20 minutes, some 1 µs twenty times a second) |
| [x] | **9.8** The replay on the screen: its bar with laps, speed and seeking, the choice of car and view, and the followed car's HUD and its row (`ReplayBar.tsx`, `ReplayHud.tsx`, `replay-view.ts`); opened with T, from the pause and from a race's result. Followed cars are heard with the player's own sound, and another model's windscreen shows no drops. The bar's highlights, flashback and video buttons come with 9.10, 9.9 and 9.11; the web's layout for phones isn't ported | L | A race is watched from start to end with keys, mouse and pad |
| [ ] | **9.9** Flashback: driving on from a moment of the replay, in practice and in races against the computer (`flashbackReplay` in `drive-session.ts`), and what it costs a lap and the track limits | L | The car, the others and the race go on from there as in the web; no lap driven so counts as a best |
| [ ] | **9.10** Highlights (`replay-highlights.ts`): contacts, overtakes, trips off the road, slides and the fastest lap, marked on the bar and played one after another | S | The same race gives the web's list |
| [ ] | **9.11** A clip of the replay as a video file with sound (`replay-clip/`). The web uses the browser's encoders; here it needs a library (FFmpeg, from system packages), also in the AppImage, the Windows zip and the Flatpak. *To decide: whether we want it* | L | A minute of replay plays in an ordinary player, picture and sound together |
| [ ] | **9.12** The career's rules (`ladder.ts`, `career-state.ts`, `rivals.ts`, `score-v2.ts`, `round-tally.ts`, `adaptive-ai.ts`, `live-round.ts`): seasons, rivals, points, promotion, objectives, score, opponents who follow the player's pace, and the save | L | Made-up careers played to their end are the web's to the last bit; a save of the web's reads the same |
| [ ] | **9.13** Which cars and circuits it is driven with. The web's ladders are made of its hosted cars and circuits; of those series only Coupé Cup (Scirocco), Touring Cup (R32) and Classic GT (R33) have a car on a base we can drive, and all the calendars are hosted circuits. *To decide.* Proposed: a ladder of our own, made from what the player has installed: series by class and power, calendars from circuits with a pit lane, the web's rules unchanged. With only the built-in car and the Test Pad, a short one | M | A career begins with the user's own library, and goes on when a car or circuit is taken away |
| [ ] | **9.14** The career's screens (`CareerScreen.tsx`, `CareerHub.tsx`, `CareerSeasonTab.tsx`, `CareerLadderView.tsx`, `CareerModals.tsx`): starting one, season, ladder, history, the score line by line. Without the online board | L | Side by side with the web's kit pages; with keys and pad |
| [ ] | **9.15** A round driven (`useCareerDrive.ts`): test day, qualifying and race on the round's own terms, the pause menu's panel, the championship on the podium, the debrief, retries and a round left half way | L | A season from its first round to its promotion |
| [ ] | **9.16** The show before a round (`pre-race/`, `show-timeline.ts`, `circuit-stage.ts`): title, circuit drawn in 3D, flight, tyres, grid, and its row; silent until the music comes (milestone 10). Then the whole milestone's check: cost, memory, sanitizers | L | The scenes come at the web's times, and a press moves on; a career round from the show to the podium, by a person |

9.1, laps kept (`sim/lap_recording`, `sim/lap_recorder`, `sim/lap_plausibility`, `content/lap_file`):

- `LapRecorder` now gives the lap's recording with its summary: 20 samples a second with the car's place, turn, speed,
  pedals, steering and gear, and what it was driven with. The aids are the most and the realism the least of the whole
  lap, water on the line at any moment makes it a wet one, and the device is the one that drove most of it.
- `laps/` beside `settings.json`: `best/`, a file for each circuit, car and class, `latest/`, one for each circuit and
  car, and `summaries.json`, a list that is made again when it is missing. Each lap is one of the web's own `.json`
  files. They are written on a thread of their own, whole or not at all; what can't be read is taken as no lap.
- Practice only, and alone on the circuit, as in the web version. A cut lap or the autopilot's is only the latest.
  A car or circuit from a file that isn't in the list keeps none: it has no name to keep them under.
- The delta, the lap foretold and the lap's card compare with the kept best of the class driven now. That goes for races
  too. The web's delta knows only the session's.
- There is no setting for the driver's name yet: laps say "Driver", the web's name until one is given.
- `lap_plausibility` is ported and tested but nothing calls it: the web puts only laps for its online boards to it, not
  a file that a player opens (9.2). Its limits are the web's cars', and a mod may well be faster.

9.2, the ghost (`sim/lap_ghost`, `app/ghost_car`, `render/car_field`):

- The best lap's car of the class driven now, in practice alone. It is where the web's is to the last bit, over made-up
  laps of two circuits, also when the lap is of another version of the circuit and is moved onto this one.
- It is one more car of the field, drawn last and see-through: 30 % of it, less within 12 m of the player's car and
  nothing within 4 m. It has no shadow, dirt or headlights. The mirrors show it, the car's reflections don't.
- "Save ghost file" on the lap's card writes the last lap to Downloads, under the web's name for it. Settings › Driving ›
  Driving aids has "Best-lap ghost" and "Ghost's lap": the best, or a file for this circuit found in Downloads, Documents
  or on the desktop. A chosen one stays until the car or circuit changes. `--ghost FILE` does it from the command line.
- The ghost of another listed car's lap looks like that car, in the model's own paint. A car that isn't there is shown as
  the player's, without a word.
- Not ported: the outline round the ghost of the web's Ultra preset, which the port hasn't.

Left to milestone 11, as they need the online boards: time trials and the weekly challenge (`time-trial.ts`), the lap board and
its row in the HUD, other drivers' laps as ghosts, the career's board, replays of online races.

### Later milestones

Split into steps of the same size when we reach them.

| Milestone | Contents | Needs |
| :-- | :-- | :-- |
| **10. Full sound** | Layered banks, other cars in 3D, contact noise, spotter, music | 4 |
| **11. Online** | Protocol 5 wire format, rooms over WebRTC, fair play in them (`contact-guard.ts`), boards (the HUD's lap board and the career's too), time trials and the weekly challenge, accounts | 8, constraint 4 |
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
