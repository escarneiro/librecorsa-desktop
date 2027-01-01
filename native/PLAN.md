# Native desktop port: plan

A port of the browser game to a native application in C++ with **Qt 6** (window, menus, HUD), **Vulkan** (3D) and
**SDL3** (wheels, pads, force feedback, audio). Linux first, with nothing that blocks Windows and macOS.

Status marks: `[ ]` to do, `[~]` in progress, `[x]` done. Size is relative: S, M, L. Each step is one sitting and one
commit, and ends with something you can run. Update this file in the commit that finishes a step.

**Only what is still to do is listed step by step.** What each finished step built, left out and does otherwise than the
web on purpose is in the long version, kept in git: `git show d12094f86:native/PLAN.md` (how the steps up to 9.8 were
checked: `git show 0a1ea0163:native/PLAN.md`). When a step is finished, its line here goes and its story goes into the
commit message.

## 1. What comes next

| Order | Step | Why there |
| --: | :-- | :-- |
| **1** | **14.8.5** to **14.8.8**: the rest of V4's world (the computer's driver, pit lane and flashback, the program on it, the room's computer drivers) | Asked for on 1 January, in order; upstream drives every car through it, and races on V4 as the web's need it |
| 2 | **11.12.1** Laps, ghosts and careers carry the physics number | V4 drives in the program since 14.7, but its laps aren't kept until this; part of the same request |
| 3 | The next release: the Windows zip links again (MinGW has no `roundeven`, which CORE-MATH calls since 14.2), a new version number | `native-0.3.0` has no downloads (C.6) and no V4 |
| 4 | **11.12.2**, the local parts of **11.13**, and **11.15** need no V4; **11.12.3**, the real boards and **11.14** wait for the owner (11.14 also for 14.8) | The web's boards take only V4 laps since 25 December |
| 5 | The rest of **15**, then **13** and **12** | By what players ask for; good fillers between large steps: 13.3, 13.7, 15.3 |

## 2. Done

| Milestone | What it brought | Finished |
| :-- | :-- | :-- |
| **0** to **4** | Skeleton, tests against the web, the three libraries together, renderer, physics (V3), first drive with the G29 | 2026-12 |
| **5** Game shell | Menus, settings, browsers, garage, track map. Translations moved to 13.2 | 2026-12-20 |
| **6** Real content | Converted circuits and cars, liveries, lamps, instruments; the circuit importer mended | 2026-12-24 |
| **7** Graphics | Shadows to clouds, after the web's High. What was kept for later is in 13 | 2026-12-25 |
| **8** Racing | Pits, damage, computer drivers, races, flags, qualifying, the show, any wheel calibrated | 2026-12-27 |
| **H** The HUD | All sixteen layouts of the web's, and the editor | 2026-12-28 |
| **A** Assetto Corsa's cars | They drive as there: TC, ABS, differential, toe (A.1 to A.5). A.6 to A.8 moved to 13, A.9 to 14 | 2026-12-27 |
| Mods panel, Settings | Import, convert, switch off; .zip, .7z and .rar; what drives, chosen in Settings | 2026-12-31 |
| **9** Laps, replay, career | Laps kept, ghosts, telemetry page, replay, clips, flashback, career. Telemetry over UDP moved to 13.1 | 2026-12-31 |
| **10** Sound | Kerbs, road, sound with a place, other cars, spotter, music | 2026-12-31 |
| **11** Online, as far as 11.11, and 11.16 | Private rooms with races, computer drivers, race control and spectators, on the web's own room server, in the AppImage and the Windows zip too | 2026-12-31 |
| **15.1** Race control's mended rules | As upstream's of 26 December: a course cut costs at most 30 s, places count only if taken from cars that race, riding a wall costs every 3 s, no passing under the virtual safety car | 2026-12-31 |
| **C.1** to **C.3** Content | Six circuits that come with the releases, and their credits | 2026-12-31 |
| **P.1** Packaging | Flatpak, AppImage, Windows zip; `native-0.1.0` and `native-0.2.0` published | 2026-12-29 |

## 3. Decisions

| # | Decision | Why |
| :-- | :-- | :-- |
| 1 | C++20 for everything, physics included. All native code in `native/` | The web game stays untouched and is the reference |
| 2 | **Qt owns the window and events. SDL3 never opens a window**: joysticks, haptics and audio only | Two libraries owning windows is how this combination fails |
| 3 | Our own Vulkan 1.3 renderer on a `QWindow`; QML is drawn to a texture with `QQuickRenderControl` and laid over it | Control of frame pacing, HDR, triple screens and VR |
| 4 | The simulation is plain C++ without Qt, SDL or Vulkan, on its own thread, in `double`, with V8's own math (`core/jsmath`) | Tests run from a terminal, and results don't change with compiler or system |
| 5 | What is arithmetic is compared with the web's own code to the last bit (`tools/*-reference.ts`), pictures by eye beside it | Finds the exact function and step where we differ |
| 6 | Own audio mixer on an SDL3 stream; GLSL compiled to SPIR-V at build time | The web's sound is a graph that is easier to match than to bend an engine to |
| 7 | The web's data formats unchanged: `track_data.json`, `mod.json`, sound manifests, saves, messages | Content and mods work in both |

```
native/
  core/       math, JSON, files, logging               (no Qt, SDL or Vulkan)
  sim/        physics, cars, computer drivers, rules   (no Qt, SDL or Vulkan)
  career/     the career's rules
  content/    GLB, textures, tracks, mods, sounds, setups
  render/     Vulkan renderer and shaders/
  audio/      mixer, cars, music, on SDL3
  input/      devices, bindings, force feedback, on SDL3
  net/        rooms: messages, netcode, races          (no network of its own)
  online/     the network, by libdatachannel
  app/        Qt program, session, qml/
  converter/  the web's import tools, bundled
  packaging/  Flatpak, AppImage, Windows, shipped content
  tests/, tools/
```

| Thread | Work |
| :-- | :-- |
| Main | Qt events, QML, session logic, Vulkan recording and present, from the last two simulation states |
| Simulation | Steps of 2 ms; wheel input read and force sent here |
| Audio | SDL3 callback; no locks or allocation |
| Workers | Loading and decoding |

## 4. Constraints

1. **Content.** LibreCorsa's owner and the other authors asked agreed to our shipping their models as long as the game
   stays free and they are credited. Hosted models are sealed: we never extract the key. A player's own converted Assetto
   Corsa content is personal and never shipped. No content file is in git; the release builds take it from the maintainer's disk.
2. **The name** librecorsa-desktop and the project have the owner's agreement (2026-12-18). See [TRADEMARK.md](../TRADEMARK.md).
3. **The licence** is AGPL-3.0-or-later. Code under GPL-3.0 (15.7's cameras) can be used with its notice.
4. **librecorsa.org.** Private rooms on its room server, as its owner agreed (2026-12-31), with another address in Settings.
   No boards and no races at set times until the owner agrees to those too. Everything is developed against a local copy of
   the server (`cloudflare/`). Open: whether the TURN traffic they pay for may serve this program's players.
5. **The web game keeps moving.** The reference is upstream's `0c8c1a1db` (2026-12-18), the last on physics V3 before V4 came.
   Later things are taken one by one from `bac648e5e` (2026-12-30; 2,798 commits further): milestones 14 and 15.

## 5. The steps

### Milestone 11: online

Rooms are for copies of this program of the same version: the web's players drive V4, ours V3, and each refuses the other's
rooms. The wire format is the same (version 7).

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [ ] | **11.12** The boards, split so that only what the real boards take waits | L | |
| [ ] | **11.12.1** Laps, ghosts and careers carry upstream's physics number (`lap-types.ts`: `lapPhysicsVersion`, `revisionOnBoard`, the circuit's revision): V4's written in the `physicsVersion` laps already have, V3's kept; the port's own lists, deltas, ghosts (9.2's file) and careers show only laps of the physics being driven, older ones kept apart. Was 14.9's first part; needs 14.7 | M | A V3 lap and a V4 lap on one circuit, each under its own number as the web's would be, neither the other's best |
| [ ] | **11.12.2** The board client, the driver's key, laps kept back while there is no network, switches (`board-client.ts`, `board-queue.ts`, `leaderboard.ts`). Doesn't wait for V4 | M | A lap driven here stands on a local server's board, and its ghost comes back |
| [ ] | **11.12.3** Laps sent to the real boards: V4 laps only, and only when the owner agrees | S | A lap on librecorsa.org's board |
| [ ] | **11.13** The board's screens and its row in the HUD, time trials (three a week by now, with target times), the weekly challenge, the career's board (by 11.12.1's number). Against a local server it waits only for 11.12.2; the real ones as 11.12.3 | L | Side by side with the web's |
| [ ] | **11.14** Races at set times, safety rating, splits; since then also Race A, B and C, race weekends and a weekly championship (`race-schedule.ts`, `race-series.ts`, `championship.ts`). Also 14.9's rooms with the web's players: rooms and open races check one physics number (the hello's `sim`, the open race's `sim=`), so one decision for both: what desktop players on V4 send (7900010, the desktop's own, until the owner agrees to the web's). Waits for 14.8 and the owner | L | A race every two minutes on a local server, driven by two copies; with the owner's yes, a room and an open race with one web player and one desktop player |
| [ ] | **11.15** Accounts: signing in, names and the save on several computers | L | On a local server |

### Content that comes with the game, and downloads

Decided on 2026-12-31: releases carry five cars and the six circuits of C.3; everything else is downloaded from a server the
maintainer sets up. 42 cars and 31 circuits are converted and wait for it.

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [x] | **C.4** The cars on petrol alone: AMG GT3 Evo, LC-GT3, and the M4 GT3 (not in the releases: `def-content/converted/`, to be downloaded), as packages with liveries, sounds, live dashes and credits (`packaging/content/pack.py`). On V3 for now (the user, 2026-12-31) | M | Each laps the Nordschleife with the autopilot, and its figures are the web's |
| [x] | **C.5** Hybrid drive and moving wings, in the six steps below. On V3, as C.4. Done 2027-01-01 | L | As C.4 |
| [x] | **C.5.1** LC-LMDH's physics: the motor on the gearbox, its battery and dials, the power cap at the driveshafts, the plank that wears, fuel by the engine's work, its driver aids. Done 2026-12-31: its drives equal the web's. Not ported, and refused when a car has them: limits of energy a lap, lifting that charges, modes that change the motor (C.5.3, C.5.4). Left to C.5.4: how the computer drivers use the motor, so its races aren't compared yet | L | Drives equal to the web's |
| [x] | **C.5.2** LC-LMDH whole: package (`pack.py`), eight liveries, live page on the wheel, lamps, the motor's sound, battery in Blade, the motor's dials in the in-car menu and the garage. Done 2027-01-01. Two faults of the model mended here, which the web shows: dark shards in the windscreen (glass facing inwards) and its own wiper, which now sweeps. Left to C.5.6: the battery on the other HUD layouts, the menu's energy sheet. Left out: tyre brands on the sidewalls | M | Pictures and sound beside the web's |
| [x] | **C.5.3** LC25's physics: the motor on the turbo, the 2025 energy rules (what the battery gives and takes in a lap, its five modes, boost), the differential's three dials, the rear wing's flap (DRS) with its zones, and in a race its one-second rule, the leader's two laps, yellow zones and the lockout after rain, in a room too. Done 2027-01-01: its drives equal the web's, and so does the rule in 800 made-up room races. No package yet (C.5.5), no keys or HUD for it (C.5.6); how its computer drivers use the modes is C.5.4's | L | As C.5.1 |
| [x] | **C.5.4** LC26's physics: the 2026 energy rules by circuit (what the motor gives against speed, what may be charged in a lap, its slow fall), Straight Mode on every straight (the front wing alone on a wet road), Boost, and the overtake mode earned within a second at the line; the computer drivers' use of the battery, for the LC25 and LC-LMDH too, and the web's two classes of race driver, Formula and GT. Done 2027-01-01: its drives equal the web's, and so do nine races with hybrids. Mended on the way: the GT3 cars' computer drivers changed down out of corners, which the web's don't. No package yet (C.5.5), no keys or HUD (C.5.6) | L | As C.5.1 |
| [x] | **C.5.5** LC25 and LC26 whole: packages, the web's 20 Formula liveries each (rims and the driver's suit in their colours), flaps and suspension arms that move, the steering wheel's page with the flaps' sign and a setting just changed, shading baked into the model, woven carbon, the rear light, halo views, sounds. Done 2027-01-01. Left out: Pirelli's markings on the tyres (the web has their author's leave for itself alone, so the tyres are plain), a preset's name on the wheel | L | As C.5.2 |
| [x] | **C.5.6** Their energy, DRS and modes on the HUD's layouts, in the in-car menu (with its Energy sheet), the garage and the keys; the single-seater from above; the chase camera's step back under boost; what is said of a DRS zone, Straight Mode and the overtake mode at the top centre. Done 2027-01-01; each of the five cars raced against its own kind. Left out: Grand Prix's face round the halo (13.12), TinyPedal's strip of an electric motor, which the web has switched off | M | The web's HUD beside ours; a race of each class |
| [x] | **C.6** Cars and circuits fetched from a server as they are wanted: a catalogue in the browsers, progress, checks, credits; the career finds what it needs there. The server is up (2027-01-01): 73 packages in the R2 bucket `librecorsa-content`, read through the Worker `native/packaging/content-server` at `https://librecorsa-content.edercarneiru1.workers.dev`, packed and signed by `packaging/content/downloads.py` (the key in the maintainer's `.work/content-key/`, its public half `packaging/content/catalogue-key.txt`). C.6.1 (underneath: catalogue, signature, downloads into `downloaded/`, `--download`) and C.6.2 (the browsers offer what is on the server: cards with size, Show › To download, Download, progress, Cancel, Try again, the card an ordinary one when it is here; Downloaded, Update and Remove in the Mods panel) and C.6.3 (the career's page downloads what a round is missing in one click, `career/content_ids.json` names the career's cars and circuits as the packages do; Settings › Driver › Downloads: on/off and the server's address) done 2027-01-01. The catalogue is asked for when a browser opens (at most every 10 minutes), never at the start | L | A circuit chosen in the browser is there a minute later; a broken download says so |
| [x] | **C.7** A circuit's own meshes with levels (`attachCircuitTiles`, `render/circuit_tiles`): each tile's level chosen by the distance to its first level's box, as the web's THREE.LOD (8 % hysteresis, nothing past `until`, the trees' reach), the rest left out of the frame and its shadows. Done 2027-01-01: the Nordschleife's 866 tiled nodes (its road, rails, posts) in 523 tiles; its frame 0.2 to 0.6 ms lighter on the RX 6600, the same pictures. The mirrors and reflections take the view's choice (the web picks again for each camera) | M | Its frame costs less, and nothing is seen changing |

### Packaging and releases

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [x] | **P.4** The next release, `native-0.3.0`: the planted mistakes skipped for .7z and .rar, the packages with libarchive and the shipped circuits, a new version number, credits on the release page | M | AppImage and zip drive a shipped circuit on a bare system |
| [ ] | **P.2** Built in CI on every tag; then Flathub. The shipped content isn't in git, so CI needs a place to take it from | M | A player installs it from the release page |
| [ ] | **P.3** Windows and macOS builds in CI, so portability doesn't rot; both tried on real computers | M | Both build and pass the tests |

### Milestone 12: hardware

Split into steps when we reach it: triple screens, HDR output, DualShock 4 and DualSense extras (rumble, light bar, gyro
steering, touchpad, triggers), other wheel brands, OpenXR.

### Milestone 13: postponed

Everything put off earlier, in no fixed order. The number in brackets is the step it comes from.

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [ ] | **13.2** Translations (5.8): the web's own `src/i18n/messages`, 14 languages with Japanese; texts of our own need translating too | M | Every text has its key, and the language changes live |
| [ ] | **13.3** Discord presence: circuit, car, session, lap and place on the player's profile, by Discord's local socket without a library (after upstream's `presence.rs`); no name is sent, and a switch turns it off. Needs a Discord application of our own | S | It shows, changes and goes away with the game; nothing is felt without Discord |
| [ ] | **13.4** An imported car's tyres heat by its own data (A.6): the importer drops Assetto Corsa's eight heating values, so the Porsche still has 52 to 63 °C after ten minutes and 2 to 5 % less grip. First a reference of Assetto Corsa's own warm-up. On V4's heat model (`v4/tyre_heat`, `ThermalV4Params`), not V3's, since V4 is to drive every car (14.1): after 14.8, when mod cars drive on V4 in the program | M | Porsche, SLS and Exige get to their best temperature as there, and can overheat |
| [ ] | **13.5** Every tyre the data has, each by its own name: Street beside Semislicks on the SLS and the Exige (A.8), and the tyre's own name ("Hypercar road") in the garage, the HUD and the lists in place of "Soft" (A.7; was 13.5 and 13.6, one cause: the importer drops AC's tyre list). On V4 through the registration's tyre choice (14.6.1) | M | Both can be chosen, drive differently and are named in every layout |
| [-] | **13.6** Merged into 13.5 (1 January 2027) | | |
| [ ] | **13.7** Gear shift paddles that move (7) | S | They move with each shift |
| [-] | **13.8** Automatic quality moved to 15.3 (1 January 2027): upstream's Settings have it now, with a lowest resolution | | |
| [ ] | **13.9** The circuits' own lights, and rain in them; three circuits' colour looks (7.10 to 7.13); Town13's street lamps, lit windows and traffic lights (C.3). Before 15.4, whose dark nights want the floodlights; Town13's lamps are needed by 15.12 too | L | Side by side with the web's at night |
| [ ] | **13.10** The visor's coloured film, a screen in place of a mirror, sparks off a car's floor (7.8, 7.9, 7.12). Due now for the sparks: the LC26 and LC25, which ship, have `floorSparks` in upstream's `vehicle-models.ts`; the film and the screen with the first car that has them | M | Side by side with the web's |
| [ ] | **13.11** Ultra (7.1 to 7.15): finer shadow maps, particles and drops moved by the graphics card, wakes and sheets of water, dirt and insects on the glass, shafts of light. Only if wanted | L | Side by side with the web's |
| [ ] | **13.12** The Grand Prix layout round an open car's halo, in the camera over the driver (`grand-prix-halo.tsx`; C.5.6) | M | Side by side with the web's |
| [ ] | **13.13** The garage's missing rows, for the first car that needs them (6.7): wing steps, cooling, bars that come off, `rebaseSavedFuel`; factory setups (5.6). Gear sets came with C.4 (`gearSets`, the setup's `GearRatioSet`). Look first at what V4's garage tables (14.6.1, 14.7) already give | M | The sheets are the web's |
| [ ] | **13.14** The importers' leftovers (was the second 13.12): the Scirocco's rear wiper isn't found (7.13); the test course's tunnel and banking, two jolts on Monza 1966's bridge (6.9); textures painted white for a low `ksDiffuse` (Sebring, perhaps Laguna Seca). Could share a batch with 15.5 | M | Each imported anew and driven |

### Milestone 14: physics V4

Upstream's new physics, for all its players since 25 December; V3, ours, isn't offered there any more. It is written in
Rust: about 35,000 lines for the cars and the ground (`lc-sim`, `lc-track`, `lc-math`) and 23,000 for the computer's
drivers (`lc-ai`). No Rust stays in this port, so it would be written anew in C++. It changed daily up to revision 10
(27 December), and not since (looked at on 1 January).

Known from the trial (branch `trial/v4-physics`, never merged): with the aids off or low, the GT-R and the Audi were better
on it, the Porsche and others need work. The build tried had none of A.2's systems (the Porsche's and the Exige's) and
dropped the wings' settings on a car with an `rhMap` (the R33).

The trial made anew on 1 January has the GT3s, which V4 knows by name. On the autopilot over 150 s at RISE and Mugello both
came 0.6 to 1.8 % less far than on V3, with 6 to 7 km/h less at the top; the Porsche the same to 0.2 %. A V4 step takes
54 to 66 µs against 18 to 19 (one car, of 2,000 µs there are): twenty cars would take over half of a core's time, in
place of under a fifth.

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [x] | **14.1** Decided by the user (1 January 2027): V4 is ported, at its revision 10 (upstream `bac648e5e`, worktree `.work/upstream-v4`). V3 stays beside it until V4 drives every car, for laps kept before and rooms with older copies (11.12.1, 11.14) | S | The user has driven both and decided |
| [x] | **14.2** Reference drives of the frozen revision, recorded from the Rust by our own tool (`tools/v4-reference`, a Rust crate that builds in upstream's worktree; the cars' files by `tools/v4-cars-reference.ts`): 8 cars × 4 drives of 8 s on a made-up road, a hash of the whole state each step and its row each second; V4's maths functions, which CORE-MATH gives to the last bit (`core/exact_math`) | S | Two runs are the same to the last bit |
| [x] | **14.3** The ground: surfaces, contact patch, asphalt's heat, rubber (`lc-track`). New library `v4/` (`tread_patch`: the 3 × 5 patch; `road`: 256 × 5 rubber, marbles, rain, best grip; `asphalt`: skin and layer under it). What V3 already had line for line is kept (5-point patch, strip loads and tipping moment, surface table, plough drag, kerb); the ground itself is `MeshGround::asV4()`: exact sine in the bumps and each layer's numbers as the LCTG wire's 32-bit floats. Not ported: the LCTG/LCTW decoders and upstream's own collider and walls (ours answer alike), the renderer's flux beyond its numbers | L | To the last bit: 99 circuit models (28,710 questions) and 24 sessions of road, against `tools/v4-reference` |
| [x] | **14.4** The tyre's parts, each on its own (`v4/`): the three-strip brush and its slide past the peak (`brush`, `slide`), the rigid-ring belt on six springs (`belt`), the corner's heat with curing, blistering, gas and leak (`tyre_heat`), flat spots in 64 bins (`flat_spot`), aquaplaning strip by strip (`tyre_water`). How the car wires them together (the relaxation lag, the belt's tie, `ThermalV4Params::from_runtime`) is 14.5's | L | To the last bit: 14 cases, 144,892 checks against upstream's Rust (`v4_tyre_reference.json`) |
| [x] | **14.5** The car: suspension, inerters, air, drivetrain, brakes, the floor on the road, aids. A second car of its own in `v4/` (upstream's lc-sim, ~17,000 lines), V3's left as it is: | L | To the last bit |
| [x] | **14.5.1** Foundations (`v4/`): the car's data as lc-sim reads it (`car_config`, made by `tools/v4-config-gen.py` from the Rust's `config/`, unknown fields refused), vectors and quaternions (`math3d`), tables (`lut`), V3's helpers as the Rust has them (`helpers`), and the small parts: pressure, brush, wear, dirt, flash heat (`tyre_laws`), hydraulics, ABS, TC, discs (`brakes`), compliance, realism, kerb hits, stall, zones (`car_laws`), gearbox, steering torque, wet tyres (`drive_laws`), road texture, the air in the road's frame and in a wake (`aero_frame`), the outline and the plank (`body_outline`), the wishbone's and strut's kinematics (`kinematics`) | L | The eight cars' data read as the Rust reads it; the kinematics' mirror and rack ratio; both compilers. To the last bit only with the whole car (14.5.3): a reference of each part on its own would have been as long as the parts |
| [x] | **14.5.2** lc-sim's kernels (`kernels`: slip relaxation, the heave axle's inerter, engine-to-gearbox torsion, the Salisbury differential, the wishbone solved in 3D, on lc-math's value types in `lc_math`), V4's suspension (`suspension`), masses, brake-by-wire, yaw past the map's edge, iron disc, wake as parcels (`car_v4`), driveline (`driveline`), the 4D air map (`aero_map`) | L | Both compilers; the map's nodes, the V4 axle's mirror, a driveline at rest. To the last bit with the whole car (14.5.3) |
| [x] | **14.5.3** The car whole (`v4/car_*`, upstream's `vehicle/`): state, placing, controls, drivetrain, heat, air, contact with walls and ground, body on the road, sub-step, step, engine health, the 2026 energy rules (`ers2026`), the 3 × 5 enveloping patch and soft ground's drag (`enveloping`, lc-track's). V4 paths only: every car on V4 has brush tyres, and the loader refuses others. The garage's wire (`setup_wire`) and lc-ai's register, spawn and calibration are 14.6's, and with them `v4_drives_reference.json` | L | The bare car (`VehiclePhysics::new` on its own data): the eight cars' four drives of 4,000 steps to the last bit, every state's hash each 10 steps (`v4_plain_drives_reference.json`, `tools/v4-reference drives CARS plain`); both compilers |
| [x] | **14.6** Cars on V4 as upstream's world registers and spawns them, then the port's own | L | To the last bit where a reference can say; the user's cars drive as in Assetto Corsa or better |
| [x] | **14.6.1** The world's spawn (`v4/spawn`): a registration read (bare config or envelope with garage, `carId`, tyre construction), V4's own values for the cars upstream measured, by id (`v4/calibration`, lc-ai's `v4_calibration` and `v4_underside`), the garage's tables, setup base and `applyChassisSetup`, the tyre choice, the car let down onto its springs, and what `spawn_car` puts on it; the garage's wire (`v4/setup_wire`, LCS4). Left to the world (14.8): fuel flows, the coverage readout, the circuit's rules, weather | M | The eight cars' four drives as the world spawns them (`v4_drives_reference.json`) to the last bit, both compilers; the wire as upstream's own tests of it |
| [x] | **14.6.2** The port's cars registered on V4 (`CarData::v4Registration`): the eight models by upstream's envelopes (`content/cars/v4-cars.json`, a copy of `v4_cars_reference.json`), a changed car by its physics file on its model's V4 config, with the model's garage tables, its fuel and how the model's tyres are built, no `carId` (`serializeCarConfigEnvelopeJson(vehicle, own)`). Nothing drives on it yet: the app's choice of physics is 14.7 | S | Equal to upstream's for the eight models and the test content's Bonneville (`v4_mod_envelopes_reference.json`, `tools/v4-mod-envelopes-reference.ts`), and for the player's nine mod cars (by hand, `MODS=`); each spawns and drives 6 s on V4 |
| [x] | **14.6.3** A.2's systems on V4: the `desktop` toe in the garage's tables and the stability control's brakes (`brakeLock`) in V4's own differential config, by the registration; the lock and brake share by a table (`v4/own_controls`: V3's `RunningControl` on readings from the V4 car, setting its preload and bias before each step); one wheel braked to turn is named as missing (V4 can't add brake torque; the user's Porsche has it). Rear steering came in 14.7.1. The port's own in `car_aero`: the garage's wing clicks and aero package turn the wings of a car with a map of ride heights (the R33, the LC25), which upstream's V4 leaves alone | M | Upstream's drives unchanged to the bit; the user's nine mod cars as upstream registers them with their own parts laid on; a made-up car's lock follows its gear and its share its speed; four clicks give the R33 more downforce and less speed. Driving them against Assetto Corsa waits for the app on V4 (14.8) |
| [x] | **14.7** Around it: the program's cars on V4, garage rows, pads' and wheels' force, HUD, damage, contact, sound's inputs, replay | L | Self-test and suites |
| [x] | **14.7.1** The player's car on V4 (`--physics v3|v4`): `Vehicle` hands its steps to another physics (`sim/other_physics`, the trial's hooks), `v4/vehicle_link` spawns the car from its registration, takes what the program holds each step (place, air, road, rubber, damage, wake, dials, hands), runs the car's own controls and writes V4's state back into `VehicleState`, so HUD, sound, force and replay read it as V3's; the program's walls through V4's `WallQuery`. Rear steering on V4 as the rear wheels' toe offsets. Rooms: a number of the desktop's own on V4 (not the web's V4 nor V3). The other cars stay on V3 | M | Through a `Vehicle`: at rest on its springs, 6 s of throttle; the LC-GT3 and the user's Porsche lap RISE by the autopilot in the program; rear steering both ways as V3's; suites and self-test |
| [x] | **14.7.2** Settings › Driving › On the track › Physics (`desktop.physics`, V3 or V4, from the next drive; `--physics` wins over it); the other cars on V4 too, in less detail as upstream's world drives them (AI-lite: two substeps); laps driven on V4 aren't kept until they carry a number of their own (11.12.1) | S | The wheel's pull in a steady corner the same way round as V3's and of a like size (V3 0.20, V4 0.25); the garage's wing clicks reach the car through the program's vehicle; another's car 35 % cheaper; eleven cars on V4 at RISE, 522 us a step (V3 385) |
| [x] | **14.7.3** What the rest of the program reads and sets on V4: the place in the lap, the flaps by the circuit's zones and the race rule, and a 2026 car's battery filled at the line, all by the program's own rules (V4 only follows the flaps: `flapsFromOutside`, the port's own, until the world gives it zones in 14.8); the battery as a share both ways, coolant, motor; engine and wheel speeds set by the program (carried in the pit lane). Contact, damage, aids, replay and flashback needed nothing: they go through the state and `place`. Left for 14.8: the driver's energy modes, boost and overtake mode (V4 deploys by its own plan) | S | The LC25's flaps cut V4's drag; the LC-LMDH's and LC26's batteries drawn and filled; a car carried at 16 m/s drives on at it; both hybrids lap RISE on V4 in the program, the LC25 with its wing open on the straight |
| [ ] | **14.8** V4's world (`lc-ai`, 22,700 lines, of which 14.6.1 took the calibration): on V4 upstream drives every car through it, the player's too, while the web's field keeps race control, strategy and racecraft (which the port has since 8.x) and hands V4 speed caps and lines (`v4-field-link.ts`, `v4-field-car.ts`, `v4-ai-field.ts`). Split, each part against upstream's Rust by `tools/v4-reference` where it can be: | L | Whole races as upstream's; rooms' races as the web's |
| [x] | **14.8.1** The world's frame (`v4/world`): car slots, the 500 Hz step in its two phases, spawns let down once (`settled.rs`), what the session tells a car (`session.rs`), the circuit's rules (`circuit.rs`), lap clock, fuel, pit limiter, the 2026 energy rules, the road's rubber (`lc-track`'s `evolution.rs`), V4's own wake (`wake_v4.rs`), sky and air | L | Cars on recorded inputs through the world on a circuit of the test content, as upstream's world, to the last bit | Done: `v4/world` (`world`, `session`, `circuit`, `energy_rules`, `fuel`; `spawn` split as `settled.rs` is); `tests/v4_world_test.cpp` against `v4-reference world` (`tests/v4_world_reference.json`): seven scenes of two or three cars on flat ground between two barriers, with rubber, rain, the sky, wind, live controls, race sessions, flaps and energy buttons, every car's row hashed every ten steps, to the last bit with both compilers. Not on a circuit: upstream's `SimWorld` takes only its own flat ground or an LCTG collider, and the collider was compared in 14.3. The lap clock, the off-track distances and stuck or dry cars need the AI track: 14.8.4 and 14.8.5. The pit limiter's law is ported, not yet driven (no scene sets it: 14.8.6) |
| [x] | **14.8.2** Contact and damage (`contact_box`, `obb`, `damage`) | M | Two cars meeting and a wall hit, to the last bit | Done with 14.8.1: `obb`, `damage`, the contact box, and `control` (a computer car's hands after a knock, from 14.8.5: upstream gives every car but the grid's first one, so a contact changes its inputs); barriers as upstream's LCTW grid. Planted mistakes: 5 of 11 caught; the others (the grid's first car wrecked, the energy cap, the contact's speed cap, the catch at the reaction's end, a spin from racing) lie on paths no scene reaches yet |
| [x] | **14.8.3** The player's driver layer (`driver_aids.rs`): steering assist for keys and pads, the rim's rate, traction control and ABS as V4 has them, in place of the port's V3 electronics for a car on V4 | L | Recorded devices through it into the car, to the last bit | Done: `v4/world/driver_aids` (both JSON forms, the assist, the rim, the two-stage TC, the four-channel ABS, the downshift by drive; V4's branches only), in the world as upstream's (`setDriverAidsJson`, `setDriverDevices`, live dials onto it, reset at a recovery and a race's start). Eight scenes more in `v4-reference world` (keys, a pad with and without its free wheel, a slide caught, a long corner, a wheel's rim with the add-on aids, a road car's TC, a table of TC levels, the layer taken away), the slot's row now with the TC's and ABS's cuts and the last steer: to the last bit with both compilers. Planted mistakes: 9 of 12 caught; missed the pad's learned peak held to 15 % (no scene learns that far), a raw ignition cut (the world's inputs never carry one) and the downshift's look ahead (it only counts gaining speed off the throttle, downhill). Not yet in the program: that needs the web's serializer (`v4-aids-serializer.ts`) from the port's cars and settings, and the player's car in the world: moved to 14.8.7 |
| [x] | **14.8.4** The computer's plans: the circuit as it reads it (`spline`), limits, speed plan and drive plan (`planner`), both g-g-v tables, water, full lock, beside another car, a mod car's limits | M | Plans as upstream's, number for number | Done: `v4/world/ai_track` (the AI track, the barriers' cuts, projections, the circuit's air), `planner` (limits, speed and drive plans, the plan made a little at a time), `ggv_tables` (V3's and V4's, written by `tools/v4-ggv-gen.py` from upstream's), `wet_plan`, `lock_line` (the line within the lock, and the speeds beside the line), `world_limits` (`World::carLimitsJson`: a table given or measured on the car's own physics, with the computer's ABS `aiAbsV4`). `tests/v4_plans_test.cpp` against `v4-reference plans` (`tests/v4_plans_reference.json`): three made-up circuits (a stadium and hairpins between the world scenes' barriers, a lumpy banked ring) with every car's limits, plans dry, with the whole pull and on water, lock lines, beside speeds, wet shares, the rubber's grip in the wet and the measured tables: to the last bit with both compilers. Planted mistakes: 10 of 12 caught; missed a barrier too low to hit (the barriers here are all 1.2 m high) and the wet share's load transfer held to 0.9 (never reached). Not tested yet: `WaterWatch` and `WetKey::limits` (lc-ai keeps them to itself: through the driver in 14.8.5). Nothing in the program uses them until 14.8.7 |
| [ ] | **14.8.5** The computer's driver (`driver`, `world/field`; `control` came with 14.8.2) | L | A lone lap, then twenty cars on one circuit, to the last bit |
| [ ] | **14.8.6** Pit lane (`world/pit`), the flashback's snapshots, the other players' cars (`world/remote`) | M | A stop and a flashback as upstream's |
| [ ] | **14.8.7** The program on V4's world: the web's glue (`v4-field-link`, `v4-field-car`, `v4-ai-field`, `v4-realism`, `v4-cap-limits`, the drive controller), the port's field handing it caps and lines, the player's car through the world too (its fuel, energy modes, boost and overtake), and through 14.8.3's driver layer in place of the V3 assist and electronics: the driver layer's JSON as the web's `v4-aids-serializer.ts` makes it from the car and the settings (pad and keyboard tuning, the car's electronics and dials), the devices from `PlayerInput` | L | Races beside the web's on V4 (how to run the web's field headless on V4 to be found); suites and self-test |
| [ ] | **14.8.8** The room's computer drivers (11.9, `sim/room_computers`, on V3) onto it; 11.9's comparisons with the web's rooms made anew | M | Rooms' races as the web's |
| [-] | **14.9** Moved (1 January 2027): laps, ghosts and careers kept apart are 11.12.1; rooms with the web's players go with 11.14 | | |

### Milestone 15: new from upstream

What came between `0c8c1a1db` and `bac648e5e` and suits this program. Compare with that commit's own code (its worktree is
`.work/upstream-new`); check first what we already do otherwise.

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [ ] | **15.2** Practice and race: the 3, 2, 1 before a flying lap, driven by the autopilot up to GO (`lead-in.ts`); "Corners" starts on the straight before; a tow in a race keeps fuel and tyres; retiring; the setup locked while a race is on; no lap lost by turning into the pits | M | The rules equal the web's; seen in a drive |
| [ ] | **15.3** Graphics: Very Low, a Custom tile, a frame limit of one's own, the performance overlay's levels; a shadow under every car on Low; automatic quality, which steps down on frame drops, never above the preset chosen, with a lowest resolution (was 13.8; 7.3) | M | Each has its row, Very Low costs clearly less than Low, and a weak card holds its rate |
| [ ] | **15.4** The picture (after 13.9's floodlights): nights really dark without floodlights, barriers lit better by the headlights, haze on the horizon and a glow round the sun, warmer low sun, brighter rain by day | M | Side by side with the web's |
| [ ] | **15.5** The converter's news: Check first (a trial drive before converting), choices of base, class and sound, faults in a car's data mended and listed, Convert again, brake discs of the car's own size, a pack that goes on past a failure, Repair tools. Single-seaters' DRS with C.5 | L | The user's cars converted anew, each change named |
| [ ] | **15.6** Pads and wheels: what a pad vibrates for, a warning before a wheel locks, help in catching a slide, a pedal on a whole stick, mouse steering, force that comes in gently after a reset, more wheels recognised | M | On the DualShock 4 and the G29 |
| [ ] | **15.7** Replays as on TV, 1: each circuit's own trackside cameras that turn, zoom and focus, CamTool's files, a desk to place one's own (`replay/camtool/`, GPL-3.0); the race heard from where the camera stands; smoke and spray in the replay | L | A CamTool file films the same as on the web |
| [ ] | **15.8** Replays as on TV, 2: the director that follows fights and passes, the graphics (tower, driver cards, clock; three looks), in clips too; cuts in time with the music | L | The same cuts as the web's from the same race |
| [ ] | **15.9** Opponents in different cars of the player's class, in single races and the career (`race-groups.ts`) | M | A mixed grid races to its end |
| [ ] | **15.10** The racing line of the quickest players, for the drawn line and the computer (`player-lines.ts`, 51 circuits). Their laps were driven on V4: after 14.1 | M | The computer is quicker on it, or it stays out |
| [ ] | **15.11** HUD and Settings: the Telemetry layout, the radar's size and place in every layout, a notice when muted, a search in Settings, settings that do nothing greyed out with the reason, the new loading screen | M | Side by side with the web's |
| [ ] | **15.12** Free roam in Town13: streets without laps, traffic, people, the street map, speed traps and sprints, damage, sounds of the city; then with friends in a room. The city is already in C.3. A milestone of its own when it is wanted | L | To be split |

Taken elsewhere: new boards, trials and open races (11.12 to 11.14), Japanese (13.2), Discord (13.3), the new cars and
circuits (C.6). Already here: no flake in the paint, soft exhaust smoke, forests that change level tree by tree, the
driving device. Not planned: what serves phones, touch, browsers or the site, SteerLink, the holiday lights.

### Faults found

| | Step | Size | Done when |
| :-- | :-- | :-: | :-- |
| [x] | **F.1** A lap marked INVALID on entering the pit lane (Watkins Glen, RISE, everywhere). Not a fault: no penalty is given (track limits stay 0); the lap timer spoils a lap that goes through the pit lane on purpose, as the web's `followPitLane` does, since a lane can be the shorter way round. Left as the web has it (the user, 2027-01-01); a neutral "IN LAP" word instead of INVALID was offered and declined | S | Closed: not a fault |

## 6. Risks

| Risk | What we do about it |
| :-- | :-- |
| Upstream moves faster than we port (2,798 commits in twelve days) | Single things from a fixed commit, never a merge; V4 only from a frozen revision |
| The compositor may not hold us to the screen's rate (KWin with Mesa takes about 260 frames/s on a 60 Hz screen) | Never take time from the frame count; our own limiter (`app/frame_limiter.hpp`) |
| Small numeric differences grow into different laps | Short traces and single functions first; `jsmath`; no fused multiply-add in `sim/` (`-ffp-contract=off`) |
| Wheel hurts someone or gets stuck | Force limit, ramp-in and stop key |
| Much is tested by machine only | A person drives each part before a release says it works; real Windows and macOS are untried |
| macOS lacks native Vulkan | MoltenVK; keep to features it supports |

## 7. How we work

1. One step at a time, in the order of section 1. Say "do step P.4" to start.
2. Read the reference for that step first, including its header comment and its `verify-*.ts` suite.
3. Port behaviour before improving it. Fixes that change results go in separate commits.
4. A step is done when its check passes and has been run, not when the code compiles.
5. Decisions and surprises go in this file; the story of a finished step in its commit message.
