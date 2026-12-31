# Making mods

A mod package adds circuits, cars or liveries to LibreCorsa without changing the game's code. This guide explains how to make one, test it and share it.

| You want to                                      | Read                                                            |
| ------------------------------------------------ | --------------------------------------------------------------- |
| Convert a car or circuit from another game       | [Importing mods from other games](importing-mods.md)             |
| Paint a livery                                   | [Painting liveries](LIVERIES.md), then [Liveries](#liveries-for-built-in-cars-skins) here |
| Make a package by hand                           | [Quick start](#quick-start)                                      |
| Look up a field in `mod.json`                    | [`mod.json` reference](#modjson-reference)                       |
| Give a car its own sound                         | [Custom sound banks](#custom-sound-banks)                        |
| Give a car its own handling                      | [Custom physics patches](#custom-physics-patches)                |
| Offer packages for download                      | [Sharing packages through a catalogue](#sharing-packages-through-a-catalogue) |

**Where mods work:** in the LibreCorsa desktop app (also called [the launcher](../launcher/README.md)) and in a clone of the repository. The game on librecorsa.org doesn't load mods.

> **Using librecorsa-desktop, the native port?** It reads the same packages, but not everything here: it drives cars on fewer of the game's models, and it has no catalogues. [Its own guide](../README.md#adding-cars-and-circuits) says how to install packages there.

> **Packages hold data only, never code.** Scripts, shaders and HTML are never accepted or run, because the game keeps your driver identity key and saves in the same place.

## Quick start

1. **Make a folder** named after the package, such as `jdoe.monza-66`.
2. **Put your files in it**, with a `mod.json` that describes them. Start from the [example](#modjson-reference) and delete the parts you don't need.
3. **Check it**, from a clone of the repository:

   ```bash
   npm run mod -- check path/to/jdoe.monza-66
   ```

4. **Install it.** Copy the folder to `Documents/LibreCorsa/mods/`, or import it in the game's **Mods** panel. In a clone, see [Testing in a clone](#testing-in-a-clone).
5. **Share it.** Make a zip with `npm run mod -- pack path/to/jdoe.monza-66`. Others import it in the Mods panel.

## How mods behave in the game

- **Leaderboards and weekly challenges:** laps on a mod circuit or in a mod car are never sent. A mod livery on one of the game's own cars changes only its looks, so those laps count.
- **Best laps and ghosts:** saved on mod circuits. In a mod car, lap times last only until you close the game, and never replace those of the car it is based on.
- **Private rooms:** the host can choose a mod circuit. Guests need exactly the same package, or they can't ready up and sit the race out.
- **What other players see:** never your mod car, only the built-in car it is based on.
- **When you drive the base car instead:** in scheduled open races and weekly challenges, always. In private rooms, qualifying included, only if the mod car has its own physics.

### If a mod stops the game from starting

Open the game with `?mods=off` in the address, such as `/play?mods=off`. No mod is loaded, but the **Mods** panel still lists them. Switch off or remove the faulty one, then press the panel's restart button.

## Package layout and limits

A package is a folder with `mod.json` at its top:

```text
jdoe.monza-66/
  mod.json
  README.md                  notes for players (optional)
  monza/track_data.json      circuit data, made by scripts/tracks
  monza/monza.glb            the circuit's model
  monza/scenery/trees.glb    scenery named in track_data.json
  skins/blue/…               a livery for one of the game's cars
  cars/gt-x/gt-x.glb         a car's model
  cars/gt-x/thumb.webp       its picture in the car browser (optional)
  cars/gt-x/audio/…          its sound bank (optional)
  cars/gt-x/skins/red/…      its liveries
```

The game refuses a package that breaks these rules:

| Rule       | Detail                                                                                                       |
| ---------- | ------------------------------------------------------------------------------------------------------------ |
| File types | `.glb`, `.gltf`, `.bin`, `.json`, `.webp`, `.png`, `.jpg`, `.jpeg`, `.ktx2`, `.ogg`, `.wav`, `.mp3`, `.txt`, `.md` |
| Paths      | Relative to the package, with forward slashes (`/`) and no `..`                                               |
| File names | No two may differ only in capital letters, as Windows and macOS would confuse them                           |
| Links      | No symbolic links. Include the files themselves                                                              |
| Size       | At most 20,000 files and 2 GB, unpacked                                                                      |

**Zips:** any zip program will do, as long as `mod.json` is at the top or inside a single folder. The zip must be an ordinary one (deflated or stored, not zip64) with no file name twice. The launcher also imports `.7z` and `.rar` packages; elsewhere they are refused.

**Import .zip takes only mod packages.** For another game's car or circuit, use [the converter](importing-mods.md).

## `mod.json` reference

This example adds one circuit, one livery and one car. A package needs at least one of the three.

```json
{
  "format": 1,
  "id": "jdoe.monza-66",
  "name": "Monza 1966",
  "version": "1.0.0",
  "description": "The 1966 road course with the banking.",
  "credit": {
    "author": "J. Doe",
    "url": "https://example.org/monza-66",
    "license": "CC BY-NC-SA 4.0",
    "licenseUrl": "https://creativecommons.org/licenses/by-nc-sa/4.0/"
  },
  "tracks": [
    {
      "id": "full",
      "name": "Autodromo di Monza",
      "layout": "1966 with banking",
      "country": "Italy",
      "city": "Monza",
      "lengthM": 10000,
      "turns": 9,
      "direction": "clockwise",
      "data": "monza/track_data.json"
    }
  ],
  "skins": [
    { "car": "amg-gt3", "id": "blue", "name": "#7 Blue", "swatch": ["#1040c0", "#ffffff"] }
  ],
  "cars": [
    {
      "id": "gt-x",
      "title": "GT X",
      "sub": "2024 · 4.0 L V8 · rear-wheel drive",
      "badge": "GT X",
      "classId": "gt3",
      "year": 2024,
      "physics": "amg-gt3",
      "model": "cars/gt-x/gt-x.glb",
      "sound": { "dir": "cars/gt-x/audio", "limiterRpm": 7500 },
      "skins": [
        { "id": "factory", "name": "Factory", "swatch": ["#111111", "#d0d0d0"] },
        { "id": "red", "name": "Red", "swatch": ["#c00000", "#111111"] }
      ]
    }
  ]
}
```

### Core fields

| Field         | Required | Meaning                                                                                                     |
| ------------- | -------- | ----------------------------------------------------------------------------------------------------------- |
| `format`      | Yes      | Always `1`                                                                                                   |
| `id`          | Yes      | `author.name`, and also the folder's name. **Never change it**: the game would take it for another package    |
| `name`        | Yes      | The name players see, up to 80 characters                                                                    |
| `version`     | Yes      | Any text up to 32 characters, such as `1.0.0` or `2024-rc2`. Shown in the Mods panel and in rooms             |
| `description` | No       | Up to 1000 characters                                                                                        |
| `credit`      | Yes      | Who made it, and its licence. `author` and `license` are required; `url`, `authorUrl`, `licenseUrl` and `note` are optional |
| `tracks`      | No       | [Circuits](#circuits-tracks), up to 32                                                                       |
| `skins`       | No       | [Liveries](#liveries-for-built-in-cars-skins) for the game's own cars, up to 256                             |
| `cars`        | No       | [Cars](#cars-cars), up to 16                                                                                 |

- **Ids** may contain lowercase letters, digits, `-` and `_`, and start with a letter or digit. In a package's id, the author may have 16 characters and the name 24. The id of a circuit, car or livery may have 16.
- **Ids can't clash** with the game's content or another mod's. The game adds the package's id in front: `mod:<package>/<id>`.
- **Links** must start with `https://`.
- **A circuit or car by someone else** can have a `credit` of its own.

### Circuits (`tracks`)

Build the circuit first, as [Porting circuits](PORTING-TRACKS.md) describes. Then describe it here:

| Field                          | Required | Meaning                                                                                       |
| ------------------------------ | -------- | --------------------------------------------------------------------------------------------- |
| `id`                           | Yes      | The circuit's id in the package                                                                |
| `name`, `layout`               | Yes      | The circuit's name, and the name of this layout                                                |
| `country`, `city`              | Yes      | Where it is                                                                                    |
| `lengthM`                      | Yes      | Its length in metres, from 100 to 100,000                                                      |
| `turns`                        | Yes      | How many turns it has                                                                          |
| `direction`                    | Yes      | `clockwise` or `anticlockwise`                                                                 |
| `data`                         | Yes      | The path of its `track_data.json`                                                              |
| `type`                         | No       | `permanent`, `street`, `oval` or `hillclimb`                                                   |
| `defaultTimeOfDay`             | No       | `dawn`, `morning`, `noon`, `midday`, `afternoon`, `golden_hour`, `dusk` or `night`              |

In `track_data.json`, `metadata.mesh.url` and `metadata.mesh.scenery` must be paths of `.glb` files in the package, such as `"monza/monza.glb"`. Web addresses, `/tracks/…` paths, other packages' files and `.gltf` files are refused.

If you built the circuit in `public/tracks/`, `npm run mod -- from-circuit <built id>` fixes these paths and writes `mod.json` for you.

Everything else in the circuit's data works as in the game's own circuits: surfaces, kerbs, DRS zones, racing lines, AI plans and pit lanes.

### Liveries for built-in cars (`skins`)

There are two kinds, and the car decides which it can take:

| Kind             | How it works                                       | Cars                                                                        |
| ---------------- | -------------------------------------------------- | --------------------------------------------------------------------------- |
| Painted picture  | One picture, painted on a template, covers the car | `lc26`, `lc25`, `amg-gt3`, `bmw-m4-gt3`, `lc-lmdh`                           |
| Texture files    | Your files replace the model's own textures        | `mtr-496r`, `nissan-r33-jgtc`, `nissan-r32-jtcc`, `bmw-m1-procar`, `vw-scirocco-gtx`, `chaparral-2d`, `chaparral-2d-67`, `porsche-934-rsr`, `f1-2007`, `bmw-m6-gt3`, `zonda-c12r` |

`liana`, `amg-gt3`, `bmw-m4-gt3` and `lc-lmdh` also accept texture files, so that older packages still load, but their models have no textures to replace: the car keeps its factory paint.

**Fields for both kinds:**

| Field    | Required | Meaning                                                                          |
| -------- | -------- | -------------------------------------------------------------------------------- |
| `car`    | Yes      | The car it is for                                                                 |
| `id`     | Yes      | The livery's id in the package                                                    |
| `name`   | Yes      | The name players see                                                              |
| `swatch` | Yes      | Two or three colours for the livery picker, as `"#rrggbb"`                        |
| `dir`    | No       | The folder of its files. The default is `skins/<id>`                              |

A `thumb.webp` in that folder is shown in the livery picker.

**Fields for a painted picture:**

| Field    | Required | Meaning                                                                                            |
| -------- | -------- | -------------------------------------------------------------------------------------------------- |
| `atlas`  | Yes      | The picture in the livery's folder: `.png`, `.webp`, `.jpg` or `.jpeg`, square, 1024 to 4096 pixels. 2048 × 2048 is best |
| `finish` | No       | `gloss` (the default), `satin`, `matte`, `metallic` or `chrome`                                     |
| `layout` | No       | For `lc26` and `lc25`, the template you painted on: `views` (the default) or [`unfolded`](LIVERIES.md#the-unfolded-body-lc26-and-lc25) |

[Painting liveries](LIVERIES.md) has the templates. A livery for `lc26` doesn't appear on `lc25`, or the other way round; both list theirs under Installed mods.

**Fields for texture files:**

| Field     | Required | Meaning                                                                                                   |
| --------- | -------- | --------------------------------------------------------------------------------------------------------- |
| `files`   | No       | The files the livery has, if it doesn't replace them all. The rest stay as the model has them. Can't be used with `atlas` |
| `variant` | No       | A version of the body, on cars that have several, such as `"sebring"` on `chaparral-2d` and `chaparral-2d-67` |

Name the files exactly as in `public/cars/<car>/skins/<skin>/`.

### Cars (`cars`)

A mod car has its own model and drives on the physics of one of the game's cars, its **base**. It takes the base's handling, garage ranges, tyres and AI, unless you add a [physics patch](#custom-physics-patches).

| Field           | Required | Meaning                                                                                                  |
| --------------- | -------- | -------------------------------------------------------------------------------------------------------- |
| `id`            | Yes      | The car's id in the package                                                                               |
| `title`         | Yes      | Its name                                                                                                  |
| `sub`           | Yes      | A line under the name, such as `"2024 · 4.0 L V8 · rear-wheel drive"`                                     |
| `badge`         | Yes      | A short label, up to 16 characters                                                                        |
| `classId`       | Yes      | Its class in the menus: `f1`, `gt3`, `proto`, `classic` or `road`                                         |
| `year`          | Yes      | Its year. For an `f1` car, it also decides between DRS and the 2026 Overtake Mode                         |
| `physics`       | Yes      | Its base, or its base and a [physics patch](#custom-physics-patches)                                      |
| `model`         | Yes      | Its `.glb`, laid out as the game expects ([Porting cars](PORTING-CARS.md)). `scripts/cars/port_ac_car.py` makes such models |
| `sound`         | Yes      | A [sound bank](#custom-sound-banks) of its own, or one of the game's cars, such as `{ "car": "amg-gt3" }` |
| `skins`         | No       | Its liveries. The first describes the paint already on the model. The others are texture files in `<model folder>/skins/<id>/` |
| `bodyPlan`      | No       | Its outline at barrier height, for hitting walls. `scripts/cars/measure-car-plans.ts` makes one           |

The bases are `f12026-car`, `f1-2007`, `amg-gt3`, `bmw-m6-gt3`, `lc-lmdh`, `mtr-496r`, `zonda-c12r`, `nissan-r33-jgtc`, `nissan-r32-jtcc`, `bmw-m1-procar`, `porsche-934-rsr`, `chaparral-2d`, `chaparral-2d-67`, `vw-scirocco-gtx`, `liana` and `ka100`. `lc26` and `lc25` can be bases too, but take no physics patch.

## Checking and packing

These commands need a clone of the repository. They use the game's own rules, so a package that passes here is one the game accepts.

```bash
# Check a package, and print the content hash that online rooms compare
npm run mod -- check path/to/jdoe.monza-66

# Check it and make a zip
npm run mod -- pack path/to/jdoe.monza-66 [out.zip]

# Make a package from a circuit built in public/tracks/<id>/
npm run mod -- from-circuit <built id> [--id <circuit id>] [--package <author.name>]

# Make a package from a converted car described in a JSON file
npm run mod -- from-car path/to/spec.json

# See every command
npm run mod -- --help
```

`check` looks at `mod.json`, the file names and types, whether every named file is there, circuits' data, physics patches and livery pictures.

Each command ends with `done: <what it did>` or `failed: <why>`. The converter's commands, `import` and `inspect`, are in [Importing mods from other games](importing-mods.md).

### Testing in a clone

The Mods panel can't import packages under `npm run dev`. Put the package's folder in `public/mods/` instead, and list it:

```bash
npm run mod -- index
```

Run this again whenever you change a file. `import`, `from-circuit` and `from-car` do it for you when they write to `public/mods/`.

Importing in the panel does work in the launcher, and in a production build (`npm run build`) served on `localhost`.

## Sharing packages through a catalogue

A catalogue is a list of packages that players can download from the game's **Mods** panel. Each has a **Get** button, which downloads the package, checks it and installs it. An installed package shows **Installed**, or **Update** if the catalogue's is different.

**Only list packages whose licence lets you share them.** Whoever hosts a catalogue chooses what it offers.

### For modders

1. Pack your package with `npm run mod -- pack`.
2. Give the zip to whoever hosts the catalogue. You can add a picture with the same name, such as `jdoe.monza-66.webp` (or `.png`, `.jpg`).

A listed zip must not change by itself: the game refuses a download that differs from what the catalogue says.

### For hosts

Put the zips and pictures in one folder, then run:

```bash
npm run mod -- catalogue <folder of zips> [--base-url <url>] [--out <file>]
```

This checks every zip and writes `catalogue.json` in the folder, or to `--out`.

- **`--base-url`** is the address the zips are served from. Without it, keep the catalogue beside the zips.
- **Nothing is written** if any zip fails its check, two zips hold the same package, or a package is marked "For personal use only".
- **To update a package,** replace its zip and run the command again. Players who have the old one see **Update**.

#### Where the game looks for catalogues

The game looks in two places each time the Mods panel opens, and waits up to 6 seconds for each:

1. **Its own copy**, at `/mods/_catalogue/catalogue.json`. The launcher serves this from its `mods/_catalogue/` folder, and a clone's dev server from `public/mods/_catalogue/`. In the launcher, that folder may hold only `catalogue.json`, zips and pictures, with no folders inside.
2. **The address set when the game was built**, in `NEXT_PUBLIC_MOD_CATALOGUE_URL`: an `https://` address, or a path on the same site.

A package in both is taken from the first. If neither has anything, the panel doesn't mention catalogues. If the second can't be reached, the panel says so and offers **Try again**.

#### Serving a catalogue

- Use `https://`.
- If the catalogue is on another host than the game, send the `Access-Control-Allow-Origin` header (`*`, or the game's address) with both the catalogue and the zips.
- Serve the zips unchanged. Compressing them in transfer is fine.
- The game never keeps a catalogue's zips in its cache, and asks for the catalogue again each time the panel opens.

#### Catalogue format

The command writes this file for you. You need this section only to write one by other means.

```json
{
  "format": 1,
  "packages": [
    {
      "id": "jdoe.monza-66",
      "name": "Monza 1966",
      "version": "1.0.0",
      "description": "The 1966 road course with the banking.",
      "author": "J. Doe",
      "license": "CC BY-NC-SA 4.0",
      "licenseUrl": "https://creativecommons.org/licenses/by-nc-sa/4.0/",
      "url": "jdoe.monza-66.zip",
      "bytes": 48213775,
      "sha256": "<the zip's SHA-256, lowercase hex>",
      "hash": "<the package's content hash, as npm run mod -- check prints it>",
      "circuits": 1,
      "preview": "jdoe.monza-66.webp"
    }
  ]
}
```

| Field                               | Required | Meaning                                                                        |
| ----------------------------------- | -------- | ------------------------------------------------------------------------------ |
| `format`                            | Yes      | Always `1`. The game refuses a file with any other                              |
| `packages`                          | Yes      | Up to 500 packages. The whole file may be up to 1 MB                            |
| `id`, `name`, `version`             | Yes      | As in the package's `mod.json`                                                  |
| `author`, `license`                 | Yes      | As in its `credit`. Up to 80 and 120 characters                                 |
| `description`, `licenseUrl`         | No       | As in its `mod.json`                                                            |
| `url`                               | Yes      | The zip's address                                                               |
| `bytes`, `sha256`                   | Yes      | The zip's exact size (up to 2 GB) and its SHA-256, in lowercase                 |
| `hash`                              | Yes      | The package's content hash, as `npm run mod -- check` prints it                 |
| `preview`                           | No       | A picture's address                                                             |
| `circuits`, `cars`, `liveries`      | No       | How many of each it adds                                                        |

- Addresses may be relative to the catalogue. They must lead to `https://` or to the game's own site, after any redirect too, and may not contain a user name or password.
- A download is installed only if its size, SHA-256, content hash and package id all match.
- A wrong entry, or a second one with the same id, is skipped, and the browser's console says why. Unknown fields are ignored.

## Custom sound banks

A car can have its own engine sound: a folder of recordings, with a `manifest.json` that describes them. Name the folder in the car's `sound` field:

```json
"sound": { "dir": "cars/gt-x/audio", "limiterRpm": 7500 }
```

`limiterRpm` (1000 to 25000) is the highest engine speed in **the recordings**. The game changes their pitch so that this point falls on the car's own rev limiter. They can therefore come from an engine with a different limit. The same happens when you borrow a game car's sound.

**From Assetto Corsa:** `scripts/audio/port_ac_bank.py` converts an FMOD `.bank` file into this format.

### Files

```text
cars/gt-x/audio/
  manifest.json
  engine_int_on_2000.ogg        inside the car, on the throttle, at 2000 rpm
  engine_int_on_4500.ogg
  engine_int_on_7500.ogg
  engine_int_off_2000.ogg       inside the car, off the throttle
  engine_int_off_4500.ogg
  engine_int_off_7500.ogg
  engine_ext_on_2000.ogg        outside the car, on the throttle
  …
  trans_on_160.ogg              gearbox whine at 160 km/h (optional)
  trans_off_160.ogg
  turbo_on_16.ogg               turbo (optional)
  turbo_off_16.ogg
  oneshot_gear_up.ogg           gear changes, limiter and backfires (optional)
  oneshot_gear_down.ogg
  oneshot_shift_cut.ogg
  oneshot_limiter.ogg
  oneshot_backfire_int_1.ogg
  oneshot_backfire_ext_1.ogg
```

- **Formats:** `.ogg` (Ogg Vorbis, best at 48 kHz), `.wav` and `.mp3`.
- **Names:** the game reads them from `manifest.json`, so you can choose your own. Those above are the usual ones.

### A small `manifest.json`

```json
{
  "sampleRate": 48000,
  "loopSeconds": 2.4,
  "engine": {
    "ext": [
      { "file": "engine_ext_on_2500.ogg", "layer": "on", "rpm": 2500, "channels": 1, "rms": 0.16 },
      { "file": "engine_ext_on_5000.ogg", "layer": "on", "rpm": 5000, "channels": 2, "rms": 0.19 },
      { "file": "engine_ext_on_7500.ogg", "layer": "on", "rpm": 7500, "channels": 2, "rms": 0.22 },
      { "file": "engine_ext_off_2500.ogg", "layer": "off", "rpm": 2500, "channels": 1, "rms": 0.12 },
      { "file": "engine_ext_off_5000.ogg", "layer": "off", "rpm": 5000, "channels": 2, "rms": 0.15 },
      { "file": "engine_ext_off_7500.ogg", "layer": "off", "rpm": 7500, "channels": 2, "rms": 0.17 }
    ],
    "int": [
      { "file": "engine_int_on_2500.ogg", "layer": "on", "rpm": 2500, "channels": 2, "rms": 0.16 },
      { "file": "engine_int_on_5000.ogg", "layer": "on", "rpm": 5000, "channels": 2, "rms": 0.19 },
      { "file": "engine_int_on_7500.ogg", "layer": "on", "rpm": 7500, "channels": 2, "rms": 0.22 },
      { "file": "engine_int_off_2500.ogg", "layer": "off", "rpm": 2500, "channels": 2, "rms": 0.12 },
      { "file": "engine_int_off_5000.ogg", "layer": "off", "rpm": 5000, "channels": 2, "rms": 0.15 },
      { "file": "engine_int_off_7500.ogg", "layer": "off", "rpm": 7500, "channels": 2, "rms": 0.17 }
    ]
  },
  "turbo": [],
  "transmission": [
    { "file": "trans_on_160.ogg", "layer": "on", "drivetrainSpeed": 160, "channels": 1, "rms": 0.04 },
    { "file": "trans_off_160.ogg", "layer": "off", "drivetrainSpeed": 160, "channels": 1, "rms": 0.03 }
  ],
  "oneshots": [
    { "file": "oneshot_gear_up.ogg", "role": "gear_up", "channels": 1, "seconds": 0.15, "peak": 0.76 },
    { "file": "oneshot_gear_down.ogg", "role": "gear_down", "channels": 1, "seconds": 0.20, "peak": 0.75 },
    { "file": "oneshot_limiter.ogg", "role": "limiter", "channels": 1, "seconds": 0.80, "peak": 0.78 }
  ],
  "throttleCurve": {
    "ext": [[0.0, 0.0], [0.25, 0.55], [0.6, 0.88], [1.0, 1.0]],
    "int": [[0.0, 0.0], [0.25, 0.58], [0.6, 0.90], [1.0, 1.0]]
  },
  "lift": { "popMinRpm": 5200, "crackleMinRpm": 5600, "downshiftPopChance": 0.45 },
  "limiterRetriggerS": 0.85
}
```

### Required fields

| Field                      | Meaning                                                                                 |
| -------------------------- | --------------------------------------------------------------------------------------- |
| `sampleRate`               | Such as `48000`                                                                          |
| `loopSeconds`              | The length of the loops, usually 2.0 to 2.4 s. They must repeat without a gap            |
| `engine.int`, `engine.ext` | The engine's loops, inside and outside the car. Each needs at least one                  |

Each engine loop has `file`, `layer` (`"on"` or `"off"` the throttle), `rpm`, `channels` (1 or 2) and `rms` (its loudness).

The game blends between neighbouring loops and changes their pitch to follow the engine. The lowest loop also covers idling. **If the loops for the current view are missing or can't be read, the car uses the game's built-in engine sound.**

### Optional sounds

| Field                                                           | What it adds                                                                                          |
| --------------------------------------------------------------- | ----------------------------------------------------------------------------------------------------- |
| `turbo`                                                         | Turbo loops: `file`, `layer`, `boost` (bar on the gauge), `channels`, `rms`                             |
| `transmission`                                                  | Gearbox loops: `file`, `layer`, `drivetrainSpeed` (km/h), `channels`, `rms`                             |
| `driveline`                                                     | Makes the gearbox loops follow the driveshafts instead of the car's speed: `kmhPerRadS`, `torqueRefNm`, `coastTorqueRefNm`, `floor`, `gain` |
| `oneshots`                                                      | Short sounds: `file`, `role`, `channels`, `seconds`, `peak`. Several with one role take turns at random |
| `mgu`                                                           | An electric motor's whine: `file`, `channels`, `rms`, `baseRpm`, `fullKw`, `gain`                      |
| `skid`                                                          | Tyre squeal: `{ "int"?, "ext"? }`                                                                     |
| `tractionControl`, `wind`, `tyreRolling`, `bodywork`            | One loop each: `file`, `channels`, `rms`                                                               |

Any of the last five that you leave out is made by the game itself.

The roles of `oneshots`:

| Role                                     | When it plays                                                                                           |
| ---------------------------------------- | ------------------------------------------------------------------------------------------------------- |
| `gear_up`, `gear_down`, `shift_cut`      | On gear changes. Not when `shift.style` is `"manual"`                                                     |
| `limiter`                                | At the rev limiter: within 60 rpm of it and above 90 % throttle                                          |
| `blowoff`                                | On lifting off the throttle with more than 0.8 bar of boost                                              |
| `backfire_int`, `backfire_ext`, `pop_ext` | On lifting off, on downshifts and while coasting. Without `pop_ext`, `backfire_ext` is used              |

### Optional tuning

| Field               | What it changes                                                                                               |
| ------------------- | ------------------------------------------------------------------------------------------------------------- |
| `throttleCurve`     | How the throttle blends the `on` and `off` loops: points from `[0, 0]` to `[1, 1]` for `int` and `ext`. A straight line by default |
| `shift`             | `style` (`"sequential"` or `"manual"`), `clutchS`, `cutS`                                                       |
| `lift`              | The lowest engine speeds for pops and crackles (`popMinRpm`, `crackleMinRpm`), and `downshiftPopChance`        |
| `limiterRetriggerS` | Seconds between two `limiter` sounds. 0.9 by default                                                           |
| `loadFilter`        | A filter that opens with engine load: `coastHz`, `loadHz`, `tauS`                                              |
| `viewTone`          | Tone for `int` and `ext`: `peakHz`, `peakDb`, `peakQ`, `shelfHz`, `shelfDb`                                      |

### Recorded rev sweeps (`granular`)

Instead of blending loops, the game can play a recording of the engine revving up, cut into single engine cycles:

```text
"granular": {
  "tracks": [{ "file", "layer": "on" | "off", "source", "samples", "grains" }],
  "mix": { "int": { "<source>": gain }, "ext": { … } },
  "trigger"?, "window"?
}
```

- Each track is one mono sweep. `source` names its microphone, and `mix` sets how loud each microphone is in each view.
- `grains` lists the sample where each engine cycle (two turns of the crankshaft) starts. It has one entry more than there are cycles.
- **The `engine` loops are still required.** Other drivers' cars play them, and so do browsers that can't play sweeps (those without an AudioWorklet).

`scripts/audio/port_ego_bdl.py` makes both from an EGO `.bdl` file.

## Custom physics patches

A physics patch changes some of the base car's values: its weight, engine, tyres and so on. Everything you don't mention stays as the base has it.

1. Choose the base most like your car, with the systems it needs. A patch can't add wings, for example, to a base that has none.
2. Name the base and the patch in `mod.json`:

   ```json
   "physics": { "base": "amg-gt3", "file": "cars/gt-x/physics.json" }
   ```

3. Write the patch, with only the values you change:

   ```json
   {
     "format": 1,
     "profile": {
       "config": {
         "chassis": { "totalMassKg": 1180, "frontWeightFraction": 0.46 },
         "gearbox": { "gears": { "redline_rpm": 8200 } }
       },
       "turbo": true
     }
   }
   ```

4. Check it with `npm run mod -- check <folder>`.
5. Drive it in the game. To compare it with its base, `npm run physics:report` writes the figures of the game's own cars to `docs/physics/`.

The car runs in the same simulation as the game's own cars. Its garage ranges, AI and HUD are the base's. A new `redline_rpm` also moves the sound's pitch and the shift beep.

**If a patch has a mistake, only that car is left out.** The rest of the package loads, and the **Mods** panel names the wrong value.

### Finding a base's values

`src/lib/cars/vehicle-models.ts` names each base's files, which are under `src/lib/sim/`. For example:

- `gt3/AmgGt3Config.ts` and `gt3/AmgGt3Sim.ts`
- `classic/Porsche934RsrConfig.ts`
- `road/VwSciroccoConfig.ts`

The full list of fields is in `F12026CarSim.ts` (`CarSimProfile`, everything under `profile`) and `F12026CarConfig.ts` (`CarPhysicsConfig`, everything under `profile.config`), both in `src/lib/sim/f12026-car/`.

### Rules for a patch

- **Change only what the base has,** and keep its type: a number for a number, a list for a list. The exceptions are under [Values you can add](#values-you-can-add).
- **Keep these above 0,** as the game divides by them: masses, inertias, wheelbase, track widths, centre-of-gravity height, wheel sizes, gear ratios, the redline and shift points, steering lock, a tyre's `slip_ratio_limit`, a turbo's spool times and reference rpm, the battery's size (`ERS_MAX_CHARGE`), `brakeThermalEfficiency` and `lowerHeatingValueMJPerKg`. Other values may be 0, which often switches a part off, or negative.
- **Curves** stay `[x, y]` points with `x` rising.
- **Positions** stay `[x, y, z]`, and ranges stay two values.
- **Lists are compared item by item:** your second wing changes the base's second wing. A list that is empty in the base can't be filled.
- **These lists may change length:** `ratios` (gears), `deployStepsKw` and `regenStepsKw` (hybrid settings), and `frontRh` and `rearRh` (ride-height map). A map's `cl`, `cd` and `balance` must then have one row for each `rearRh` value and one column for each `frontRh` value.
- **`frontWeightFraction`** is between 0 and 1.
- **`totalMassKg`** is more than all four wheels' unsprung mass: 2 × `unsprungMassFront` + 2 × `unsprungMassRear`.
- **Never set `id`, `model` or `bodyPlan`.** A car's outline goes in `mod.json`.

### Common fields

Units are in brackets.

**Top level (`profile`)**

| Fields                                                                   | Meaning                                                                                         |
| ------------------------------------------------------------------------ | ----------------------------------------------------------------------------------------------- |
| `hasErs`, `hasDrs`, `turbo`                                               | Which systems it has. `turbo: true` shows boost on the HUD                                       |
| `coldPsiRange`, `frontCamberRange`, `rearCamberRange`                     | `[min, max]` (psi, degrees)                                                                      |
| `aeroPackagesDeg`                                                         | `[front, rear]` wing changes (degrees) for `low_downforce`, `balanced` and `high_downforce`      |
| `electronics`                                                             | ABS and traction control: `absLevels`, `tcLevels`, `absDefault`, `tcDefault`, `absRateHz`, `tcRateHz`, `tcMinSpeedKmh` |
| `braking`                                                                 | `lowG`, `aeroG`, `refMs`                                                                         |
| `tcMinSpeedMs`, `padLateralMu`                                            | More single values                                                                               |

**Chassis (`profile.config.chassis`)**

| Fields                                                                                          | Meaning                             |
| ----------------------------------------------------------------------------------------------- | ----------------------------------- |
| `totalMassKg`, `frontWeightFraction`                                                            | Weight with the driver but without fuel (kg), and the front's share |
| `wheelbase`, `trackWidthFront`, `trackWidthRear`, `cgHeight`                                    | Dimensions (m)                      |
| `inertia` (`pitch`, `roll`, `yaw`), `wheelInertiaFront`, `wheelInertiaRear`                     | Inertias (kg·m²)                    |
| `unsprungMassFront`, `unsprungMassRear`                                                         | Unsprung mass of each wheel (kg)    |
| `maxRoadWheelDeg`                                                                               | Steering lock at the wheels (degrees) |

**Engine (`profile.config.engine`)**

| Fields                                                             | Meaning                                                             |
| ------------------------------------------------------------------ | ------------------------------------------------------------------- |
| `powerCurve`                                                       | `[[rpm, kW], …]`, power at the crankshaft                            |
| `coastCurve`                                                       | `[[rpm, Nm], …]`, engine braking                                     |
| `throttleResponseCurve`                                            | `[[pedal, throttle], …]`, both from 0 to 1                           |
| `idleRpm`, `inertia`, `limiterCutS`                                | Idle speed (rpm), inertia (kg·m²), and how long the limiter cuts (s) |
| `torqueResponseS`, `outputPowerCap.curve`, `ramAirGainPerKPa`, `airDensitySensitivity` | Only some bases have these. `torqueResponseS` has `rise` and `fall` (s) |

**Turbo (`profile.config.engine.turbo`)**

| Fields                                     | Meaning                                                      |
| ------------------------------------------ | ------------------------------------------------------------ |
| `maxBoost`                                 | Highest boost. Torque is multiplied by 1 + boost              |
| `referenceRpm`, `spoolRefRpm`              | Reference speeds (rpm)                                        |
| `spoolUpS`, `spoolDownS`                   | Time to build and lose boost (s)                              |
| `gamma`, `displayMaxBoostBar`              | The boost curve's shape, and the gauge's maximum (bar)        |
| `throttleInBoostLaw`                       | `true` or `false`; optional                                   |

These bases have a turbo: `f12026-car`, `lc-lmdh`, `bmw-m6-gt3`, `nissan-r33-jgtc`, `nissan-r32-jtcc` and `porsche-934-rsr`. On any other, give all the fields but `throttleInBoostLaw`.

**Gearbox (`profile.config.gearbox`)**

| Fields                                                                                     | Meaning                                      |
| ------------------------------------------------------------------------------------------ | -------------------------------------------- |
| `ratios`, `reverse`, `finalDrive`                                                          | Gear ratios. `ratios` can have any number of forward gears |
| `efficiency`                                                                               | From 0 to 1                                  |
| `shiftTimeS`, `downshiftTimeS`, `upshiftCutS`, `upshiftNeutralS`                           | Shift times (s)                              |
| `shiftTorqueFraction`                                                                      | Share of torque kept during a shift          |
| `gears`                                                                                    | `redline_rpm`, `upshift_rpm`, `downshift_rpm`, `brake_downshift_rpm` (rpm) |

**Brakes (`profile.config.brakes`)**

| Fields                                      | Meaning                                                             |
| ------------------------------------------- | ------------------------------------------------------------------- |
| `maxTorqueNm`, `front_bias`                 | Total brake torque (Nm), and the front's share (0 to 1)              |
| `discMaterial`                              | `"carbon-ceramic"`, `"endurance-carbon"` or `"endurance-steel"`      |
| `handbrakeTorqueNm`, `ebbStep`, `brakeByWire` | Handbrake torque (Nm), and electronic brake settings               |

**Tyres (`profile.config.tyreCompounds.<compound>`)**

Use a compound name that the base has, such as `PhysicsTyreCompound_GT3_Soft` or `PhysicsTyreCompound_Road_Street`. The base's `compoundSlots` lists them.

| Fields          | Meaning                                                                                                     |
| --------------- | ----------------------------------------------------------------------------------------------------------- |
| `front`, `rear` | `width`, `radius`, `rimRadius` (m), `verticalRateScale`                                                       |
| `modelData`     | Grip: `Dy0`, `Dx0`, `lsExpY`, `lsExpX`, `Fz0` (N), `friction_limit_angle` (degrees), `slip_ratio_limit`, `rollingResistance`, `verticalDamping` |
| `thermalData`   | `thermalPerformanceCurve`, `optimalTempC` (°C)                                                                |
| `pressureData`  | `optimalPsi` (psi), `coldRefC` (°C), `pressureSpringCurve`                                                    |
| `camberData`    | `camberGain`, `dcamber0`, `dcamber1`                                                                          |
| `rearOverride`  | The rear tyre's own values for any of the four `…Data` groups above                                           |

**Suspension (`profile.config.suspensions`)**

| Fields                                                          | Meaning                                                                                  |
| --------------------------------------------------------------- | ---------------------------------------------------------------------------------------- |
| `front`, `rear`: `springs.wheel_rate`, `arb`                    | Springs and anti-roll bars (N/m)                                                          |
| `front`, `rear`: `staticCamber`                                 | Camber (degrees)                                                                          |
| `front`, `rear`: `droopTravel`, `rollCentreHeight`              | Travel and height (m)                                                                     |
| `front`, `rear`: `bumpStop`                                     | `range`, `rate`, `progression`                                                            |
| `front`, `rear`: `heave`                                        | `rate`, `gap`, `packerGap`, `packerRate`                                                  |
| `front`, `rear`: `hardpoints`                                   | Suspension points, as `[x, y, z]` (m)                                                     |
| `dampers_controller.front`, `.rear`                             | `base`, `heave`, `roll` and `pitch`, each with `slow_bump`, `fast_bump`, `slow_rebound` and `fast_rebound` (Ns/m), and `fastThresholdMs` (m/s) |

**Aero (`profile.config.aero`)**

| Fields                                                | Meaning                                                                                       |
| ----------------------------------------------------- | --------------------------------------------------------------------------------------------- |
| `front_lift`, `rear_lift`, `drag`                     | Coefficient × area (m²)                                                                        |
| `front_target_height`, `rear_target_height`           | Heights (m)                                                                                    |
| `airDensity`                                          | (kg/m³)                                                                                        |
| `wings`                                               | For each wing: `area`, `positionZ`, `angleDeg`, `lutAOA_CL`, `lutAOA_CD`, `lutGH_CL_mult`, `lutGH_CD_mult` |
| `rhMap`                                               | Downforce and drag by ride height: `clA`, `cdA`, `frontRh`, `rearRh`, `cl`, `cd`, `balance`. Only `f12026-car` and `nissan-r33-jgtc` have one |

### Values you can add

A patch may add these even when the base doesn't have them:

- **Single values in `profile`,** all above 0: `steerRatio`, `fuelFlowKgS`, `fuelLPerS1000Rpm`, `setupPressureRefC`, `understeerRadPerMs2` and `aiMaxKerbRiseM`.
- **A turbo** ([above](#common-fields)).
- **An electric axle** or **a hybrid or electric drive** ([below](#hybrid-and-electric-cars)).
- **A plan for the AI and HUD,** `speedProfile`, on `f12026-car`. Without one, they expect the 2026 car's corner speeds. Its fields are `massKg`, `downforceCoef`, `dragCoef`, `rearDownforceShare`, `rearWeightFraction`, `muLat`, `muLong`, `maxBrakeForceN`, `maxDrivePowerW` and `vMaxMs`, and optionally `muLoadExp`. The two shares are between 0 and 1.
- **Smaller parts,** such as a tyre's `wear` or `wetTraits`, a second bump stop (`bumpStop.hardStop`), `clutch.launchRpm`, `engine.torqueByGear` and `brakes.handbrakeTorqueNm`. The full list, with the shape of each, is `OPTIONAL_PATHS` in `src/lib/mods/mod-physics.ts`.

Where the base lacks one of these parts, give the whole part. Where it has it, give only the fields you change.

### Hybrid and electric cars

A car can have two electric motors, which share one battery:

| Motor          | Where                                             | Set in                                                              |
| -------------- | ------------------------------------------------- | ------------------------------------------------------------------- |
| At the gearbox | Drives with the engine                            | `config.ers`: `torqueLut` (rpm → Nm), `ERS_MAX_DEPLOY` (peak power), `coastLut` (rpm → Nm, drag off the throttle, which charges the battery) |
| Electric axle  | Drives the two wheels that the engine doesn't     | `config.eAxle`                                                      |

The battery holds `config.ers.ERS_MAX_CHARGE` joules, and starts full.

#### Electric axle (`config.eAxle`)

- **`torqueLut`:** `[[wheel rpm, Nm], …]`, the torque on the whole axle at full throttle. The two wheels share it. A torque of 0 at some speed switches the axle off there.
- **`vectoring`** (0 to 1, optional): torque vectoring. At 0 both wheels get the same torque. At 1 each gets it in proportion to the load on it, so the outer wheel drives harder in a corner.

It drives only in forward gears, eases off when its wheels spin, and stops with both off the ground. Without `config.electricDrive`, it never runs flat. (Older packages may have a `battery` in the axle. It still works, but `config.electricDrive` replaces it.)

#### Drive modes (`config.electricDrive`)

This replaces the base's own hybrid rules and settings:

| Field           | Required | Meaning                                                                                                |
| --------------- | -------- | ------------------------------------------------------------------------------------------------------ |
| `modes`         | Yes      | 1 to 8 modes, which the driver chooses on the HUD's ERS dial                                            |
| `defaultMode`   | Yes      | The mode it starts in, counted from 0                                                                   |
| `deployPerLapJ` | No       | The most energy the battery gives in a lap (J), as in racing hybrids                                    |
| `regenMaxG`     | No       | The hardest braking the motors do (g). 0.5 by default, at most 2                                        |
| `electricOnly`  | No       | `true` for an electric car. The engine never runs, and the motor at the gearbox drives in every gear. Put the motor's torque in `engine.powerCurve` too, for the rev range and the AI |
| `accounting`    | No       | Runs the battery [as Assetto Corsa does](#battery-as-in-assetto-corsa-accounting)                       |

Each mode has:

- **`name`:** up to 40 characters.
- **`crank`** and **`axle`:** when the motor at the gearbox and the electric axle drive. A motor left out doesn't drive in that mode.
- **`engineChargeW`** (W, optional): the engine charges the battery, up to this power. This happens below the level in `holdCharge` (0 to 1, 0.8 by default), at part throttle and off the brakes, and the car is no slower for it. The motors ease off below that level, and stop 0.5 below it. Without `engineChargeW`, the mode just uses the battery up.

`crank` and `axle` are lists of 1 to 16 stages, worked through in order:

```text
{ "input", "combine": "add" | "mult", "lut": [[x, y], …], "min", "max", "filterS"? }
```

1. The stage looks up its `input` in `lut`.
2. It adds the result to the value so far, or multiplies the value by it.
3. It keeps the value between `min` and `max`.
4. It smooths it over `filterS` seconds, if given.

The final value, from 0 to 1, is the share of its torque that the motor gives.

The inputs are `throttle`, `brake`, `gear`, `speedKmh`, `rpm`, `latG`, `steer`, `oversteer`, `slipRatioMax`, `slipRatioAvg`, `frontSlipAngleMax`, `frontSlipAngleAvg`, `rearSlipAngleMax`, `rearSlipAngleAvg`, `rearSpeedRatio`, and `none` (always 0, for a fixed value).

**Without `accounting`,** braking charges the battery in every mode: 90 % of the work the motors take from the brakes comes back, and the braking feels the same. The motors fade out over the battery's last 2 %.

#### Battery as in Assetto Corsa (`accounting`)

This replaces the two rules just above. The battery is then counted as a share of full, and `ERS_MAX_CHARGE` is only the size shown on the HUD. `regenMaxG` no longer applies, but `engineChargeW` does.

| Field                  | Required | Meaning                                                                                          |
| ---------------------- | -------- | ------------------------------------------------------------------------------------------------ |
| `crankDischargeS`      | Yes      | Seconds for the motor at the gearbox, at full power, to empty the battery                         |
| `axleDischargeS`       | No       | The same for the electric axle                                                                    |
| `chargePerJ`           | Yes      | Share of full gained for each joule. The joules are half the brakes' work, plus the engine braking's work through the gearbox |
| `recovery`             | No       | Multiplies that charge. 0 to 1, 0.5 by default                                                    |
| `heatChargePerS`       | No       | Share of full the turbo adds each second at full boost, while the boost button isn't held         |
| `brakeRearCorrectionNm` | No      | Eases each rear brake by this × `recovery` × the gear's ratio, in forward gears                   |
| `buttonOverride`       | No       | `true`: holding the boost button asks both motors for full power                                  |
| `brakeChargeOnly`      | No       | `true`: only braking charges it, in any gear (a KERS)                                             |
| `aiButton`             | No       | `true`: the AI holds the boost button when the next braking is over 100 m away, except in the top two gears |

- The controls of both motors run in every mode.
- The motors stop when the battery is empty, the lap's energy is used up, the pit limiter is on, the engine is on its rev limiter, or the car is in neutral or reverse. The motor at the gearbox also stops with the clutch pressed.
- It charges only while in gear and not full, unless `brakeChargeOnly` is set.
- The motor's coast drag slows the engine while the battery isn't full, but doesn't charge it.
- A pit stop fills the battery.

#### How the Assetto Corsa importer fills these in

You need this only to understand or correct a converted car.

| Assetto Corsa                                                       | Here                                                                       |
| ------------------------------------------------------------------- | -------------------------------------------------------------------------- |
| `ers.ini` `[KINETIC]`, `[FRONT_MOTORS]`: `TORQUE_CURVE`, `COAST_CURVE` | The two motors, and the drag                                             |
| `[FRONT_MOTORS]` `FRONT_TORQUE_VECTORING_BIAS`                      | The axle's `vectoring`                                                     |
| `DISCHARGE_TIME`, `CHARGE_K`, `BRAKE_REAR_CORRECTION`, `HEAT_CHARGE_K`, `HAS_BUTTON_OVERRIDE` | `accounting`. Without `DISCHARGE_TIME`, the battery never runs flat |
| `MAX_KJ_PER_LAP`                                                    | `deployPerLapJ`                                                            |
| `ctrl_ers_<n>.ini`, `ctrl_ers_front_<n>.ini`                        | One mode each                                                              |
| `DEFAULT_CONTROLLER`                                                | `defaultMode`                                                              |

- **A road hybrid without `DISCHARGE_TIME`:** its modes hold the charge at the motor's peak power, except those named for spending it (hot lap, qualifying, attack, push, boost).
- **On an F1 base,** `ers.ini` fills in the base's own hybrid rules instead.
- **A KERS** (`kers.ini`, as in 2009 to 2013 F1 cars and the LaFerrari) becomes a drive of the car's own on any base, F1 included:
  - It has a motor at the gearbox, with no drag off the throttle. One at the wheels (`ATTACH=WHEELS`) isn't converted.
  - It has one mode, `KERS`, which follows its `CONTROLLER` and stops while the brake is pressed. Without a controller, only the boost button works it, and the AI uses the button too.
  - From `VERSION` 3, `HAS_BUTTON_OVERRIDE` and `MAX_KJ_PER_LAP` count as well.
  - `DISCHARGE_TIME` empties it, and only braking fills it. The share of full for each joule of half the brakes' work is `CHARGE_K` ÷ (`MAX_TORQUE` × `BRAKE_LEVEL`), with `MAX_TORQUE` from `brakes.ini`.

## What mods can't do

- Add physics that the game doesn't already have. A patch only tunes what is there.
- Set their own garage ranges, AI behaviour or HUD layouts. These come from the base car.
- Replace the game's own circuits, cars or liveries. Mods only add.
- Run scripts, shaders or any other code.
