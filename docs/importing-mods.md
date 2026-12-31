# Importing mods from other games

LibreCorsa can convert a car or circuit from another game into a [mod package](modding.md) that you can drive straight away. This guide shows how, and explains when you may share the result.

| You have                              | Read                                                              |
| ------------------------------------- | ----------------------------------------------------------------- |
| A Speed Dreams car or circuit         | [From Speed Dreams](#from-speed-dreams)                            |
| An Assetto Corsa car or circuit       | [From Assetto Corsa](#from-assetto-corsa)                          |
| A circuit you modelled in Blender     | [Your own circuit from Blender](#your-own-circuit-from-blender)    |

There are two ways to convert:

- **[In the launcher](#converting-in-the-launcher)**, the LibreCorsa desktop app. There is nothing else to install.
- **[From the command line](#from-the-command-line)**, in a clone of the repository. This gives you more options.

> **Before you share anything**, read [Licences at a glance](#licences-at-a-glance). Most Assetto Corsa mods may not be shared, even after converting.

> **Using librecorsa-desktop, the native port?** Its Mods page works differently from the launcher described here. Follow [its own guide](../README.md#adding-cars-and-circuits) instead. The command line, the results and the licence rules on this page apply to both, except that the port can base cars on fewer of the game's models.

## Converting in the launcher

1. **Put the car or circuit in the import folder**, `Documents/LibreCorsa/import` (`launcher/import` in a clone). It can be:
   - the archive you downloaded (`.zip`, `.7z` or `.rar`), without unpacking it; or
   - its folder, copied from the other game:

     | Source               | Folder                                                              |
     | -------------------- | ------------------------------------------------------------------- |
     | Assetto Corsa        | `content/tracks/<name>` or `content/cars/<name>`                     |
     | Speed Dreams         | `data/tracks/<category>/<name>` or `data/cars/models/<name>`         |
     | Your Blender circuit | a folder with the `.glb` export and its settings `.json`             |

2. **Open the Mods panel** in the window the launcher opened. Another window or browser can't convert.
3. **Press Convert** beside the item, under **Convert from another game**. A download with several cars or circuits lists each one, and has a **Convert all** button.
4. **The first time, agree to download the converter's tools.** They take about 200 MB and are downloaded once, into the launcher's own folder.
5. **Wait for it to finish.** A car takes about a minute. A circuit takes a few minutes for each layout, mostly to work out the AI's racing lines.
6. **Press Restart now.** The new content is in the game.

The package is saved in `Documents/LibreCorsa/mods` (`public/mods` in a clone). A circuit with several layouts becomes one package. The panel also shows the source's credit and licence, which the package keeps.

### If something goes wrong

- **The conversion failed:** the panel says why, and at which step. The full output is under **Details**; include it in a bug report.
- **There are warnings:** the converter worked around a problem, such as a missing texture. The package can still be used.
- **You used Import .zip by mistake:** that button is for finished mod packages (the launcher calls it **Import .zip, .7z or .rar**). If you pick another game's download, the panel says what it is and offers **Put it in the import folder**.
- **No car or circuit was found:** the panel says what the download holds instead, when it can tell:

  | The download is                                                     | What to do                                                        |
  | ------------------------------------------------------------------- | ----------------------------------------------------------------- |
  | An update for a car (`data/` or `data.acd`, but no `.kn5` model)     | Copy it over that car's folder, then convert the car               |
  | Only liveries (`skins/`)                                             | Copy them into the car's folder, then convert the car              |
  | An app, an extension add-on, Content Manager presets or a lone model | It can't be converted                                             |

### Archives and folders the launcher reads

(librecorsa-desktop reads the same formats, with [limits of its own](../README.md#adding-cars-and-circuits).)

- **Formats:** `.zip`, `.7z` and `.rar` (RAR 4 and 5). You don't need 7-Zip or WinRAR. The launcher looks at the file itself, so an archive with the wrong extension still works.
- **Not supported:** other formats (`.tar.gz`, `.cab`) and archives split into parts (`.7z.001`, `.part1.rar`, `.r00`). Unpack these into a folder inside the import folder.
- **Where it looks:** up to eight folders deep, and inside archives up to two levels down. The car or circuit doesn't have to be at the top.
- **Refused:** archives that are damaged, need a password, or contain a path leading outside the archive; and folders that contain a link to somewhere else.
- **Skipped, with a warning:** links inside an archive, and file names Windows can't use (`CON`, `a:b`).
- **Stopped:** an archive that unpacks to more than 200 times its size, or to more than 48 GB.

### Safety

- Nothing in the import folder is ever run. The converter works on a copy, which is deleted afterwards.
- The converter's tools are uv, Node.js, Python 3.14 and its packages. uv and Node.js are pinned versions, checked when downloaded and again before each run. Nothing is downloaded until you agree.

[launcher/README.md](../launcher/README.md) has the details.

## From the command line

You need a clone of the repository, [Node.js](https://nodejs.org/) and [uv](https://docs.astral.sh/uv/). Some imports need more:

- **ffmpeg**, to convert a car's own sound. Without it, the car uses the sound of one of the game's cars.
- **git**, for Speed Dreams imports that download anything.

```bash
npm run mod -- import                     # list the importers
npm run mod -- import <name> --help       # show one importer's options
npm run mod -- import <name> <folder>     # convert and package
```

| Importer        | Converts                                                                    |
| --------------- | --------------------------------------------------------------------------- |
| `sd-track`      | A Speed Dreams circuit, from its folder or with `--fetch <circuit>`          |
| `sd-car`        | A Speed Dreams car, from its folder or with `--fetch <car>`                  |
| `ac-track`      | An Assetto Corsa circuit mod, from its track folder                          |
| `ac-car`        | An Assetto Corsa car mod, from its `content/cars/<car>` folder               |
| `blender-track` | A circuit you modelled in Blender, from its `.glb` and settings JSON         |

These options work with every importer:

| Option                              | What it does                                                                                       |
| ----------------------------------- | -------------------------------------------------------------------------------------------------- |
| `--package <author.name>`           | Sets the package's id                                                                               |
| `--name <text>`, `--version <text>` | Set the package's name and version                                                                  |
| `--out <folder>`                    | Sets where the package goes. The default, `public/mods/`, is read by the dev server and the launcher |
| `--keep-build`                      | Keeps the converter's working files, for debugging                                                  |

After importing, run `npm run dev` to drive the result. An import never changes the game's own cars and circuits.

To share a package whose licence allows it, make a zip with `npm run mod -- pack public/mods/<package>`. You can also offer it in [a catalogue](modding.md#sharing-packages-through-a-catalogue).

### Racing lines

When a circuit is converted, the game works out racing lines for its AI drivers, one for F1 cars and one for GT3s. Better lines take longer:

| Launcher setting | Option          | Time and result                                                                             |
| ---------------- | --------------- | ------------------------------------------------------------------------------------------- |
| **Quick**        | `--no-line-opt` | About a minute a circuit. The AI is clearly slower                                           |
| **Good**         | none            | A light search. The AI is a second or two a lap slower than with Best                        |
| **Best**         | `--best-lines`  | The full search, as the game's own circuits get. The import takes about three times as long  |

The launcher starts on Quick and remembers your choice (**Racing lines for the AI**). The command line uses Good unless you say otherwise.

`--no-ai-check` skips the test lap made for each car on the finished circuit, which saves about a minute a layout. Each car then drives its own careful way round.

<details>
<summary>How the search works</summary>

- The optimiser (`scripts/ai/optimize-lines.ts`) drives candidate lines on full physics laps. It uses every processor core but one. When running it yourself, `--jobs N` sets the number of worker threads; 0 uses none. The result is the same either way.
- In a light search, a line usually takes about a minute, even on a 21 km circuit. Slow computers are protected by a limit: the search stops after 3 minutes and the test laps after 10, and the import warns you.
- On a hill climb, a test car that moves less than 10 m in a minute is stopped.
- The game follows a circuit at 1200 points, or at one point every 5 m if it is longer than 6 km, so long circuits keep their detail.
- A page that calls the launcher's API sends `{"lines": "quick" | "good" | "best"}`. Leaving it out means Good.

</details>

## From Speed Dreams

[Speed Dreams](https://www.speed-dreams.net/) is a free racing game with over 70 circuits and 90 cars. Most are under the Free Art License, which lets you share a converted copy if you credit the authors and keep the licence.

You can convert a folder you already have, or let `--fetch` download the content. Downloads are kept in `scripts/mods/.cache/speed-dreams/` and are only used if they match the exact version the importer expects. That version is recorded in `scripts/mods/importers/sd-track.circuits.json` for circuits and `scripts/cars/speed-dreams-cars.json` for cars and shared files.

### Speed Dreams circuits

```bash
npm run mod -- import sd-track --fetch brno                              # download one by its folder name
npm run mod -- import sd-track ~/speed-dreams/data/tracks/circuit/brno   # use a folder you have
```

The package is named `sd.<circuit>`. It contains:

- the road, kerbs, run-off, grass, gravel, pit lane and barriers, rebuilt from the circuit's layout;
- the buildings, trees and terrain from its 3D model;
- its readme and licence files.

| Option                 | What it does                                                                   |
| ---------------------- | ------------------------------------------------------------------------------ |
| `--id`                 | Sets the circuit's id in the package                                            |
| `--country`, `--city`  | Say where the circuit is; Speed Dreams' files often don't                       |
| `--sd-data <folder>`   | Uses your own copy of Speed Dreams' shared data                                 |
| `--personal`           | Converts a circuit you may not share ([Licences](#speed-dreams-licences))       |

**Limits:**

- Only closed circuits can be converted.
- Grip comes from LibreCorsa's surface types, not from Speed Dreams' values.
- The path through the pit lane is approximate.
- Shadows painted on buildings are lost.
- Look for real sponsors' logos in the textures before you publish a circuit.

### Speed Dreams cars

```bash
npm run mod -- import sd-car --fetch ls2-cavallo-360r                    # download one by its folder name
npm run mod -- import sd-car ~/speed-dreams/data/cars/models/<car>       # use a folder you have
```

The package is named `sd.<car>`. It contains:

- the model, with its driver, steering wheel, wheels, liveries and picture;
- a sound bank made from the car's engine sample;
- the car's physics, applied to the closest of the game's cars. `CONVERSION.md` in the package lists every converted value and what was left out;
- the readme and licence files of the car and its liveries.

Before packaging, the importer test-drives the car: flat out, braking hard, and for a lap of RISE Motordrome. A car that spins, can't stop or can't reach a sensible speed is refused.

| Option                          | What it does                                                                    |
| ------------------------------- | ------------------------------------------------------------------------------- |
| `--base <model>`                | Chooses the game's car whose physics it starts from                              |
| `--class`, `--year`             | Place the car in the menus                                                       |
| `--id`                          | Sets the car's id in the package                                                 |
| `--category <file>`             | Gives the car's category file, if it isn't in `cars/categories/` beside the car  |
| `--no-lap`                      | Skips the test lap, but not the other tests                                      |
| `--skip-drive-check`            | Packages the car even if it fails the test drive                                 |
| `--personal`                    | Converts a car you may not share                                                 |

### Speed Dreams licences

The importer reads every readme, licence, credits and authors file in the folder, and the notices in its XML files. It converts the content only if they allow sharing a changed copy ([What counts as shareable](#what-counts-as-shareable)). Otherwise it stops and says why.

- **No licence file in the folder:** the licence in Speed Dreams' official list counts, but only for content downloaded with `--fetch`.
- **A livery that can't be shared** is left out.
- **An engine sample from Speed Dreams' shared data that can't be shared** is replaced by one of the game's sounds. A shared wheel that can't be shared stops the import.

To convert the content anyway, for yourself only, add `--personal`. The package is then marked **"For personal use only: the author's permission is needed to share it"**. Don't pass it on.

## From Assetto Corsa

Most Assetto Corsa mods may not be redistributed, and a converted mod is a copy of the mod. The importer always converts them **for your own use**, and tells you when you may not share the result.

To see whether a car or circuit will convert, without converting it:

```bash
npm run mod -- inspect <folder>
```

### Assetto Corsa circuits

```bash
npm run mod -- import ac-track <track folder>
```

Give it the circuit's folder from `content/tracks`: the one with the `.kn5` models and `ui/`. All its layouts are converted into one package. Each takes a few minutes.

| Option              | What it does                                                                                   |
| ------------------- | ---------------------------------------------------------------------------------------------- |
| `--layout <name>`   | Converts only this layout, named by its folder or by its name in Assetto Corsa                  |
| `--settings <file>` | Replaces values read from the mod ([below](#changing-a-circuits-settings))                      |
| `--id`              | Sets the circuit's id in the package, when converting one layout                                |

There is nothing to set up. The importer reads the settings from the mod, and prints each one with where it came from.

#### Changing a circuit's settings

Values the importer had to guess are marked `GUESSED`. They can be:

- the altitude (0 m), which affects air density;
- the layout's name, when there is only one;
- the country or city ("Unknown");
- the description, when the mod's is only its name.

To correct these or any other value, write it in a JSON file and pass it with `--settings`:

```json
{
  "name": "Motorsport Arena Oschersleben",
  "layout": "Grand Prix layout",
  "baseAltitudeM": 88,
  "credit": { "author": "Mitja Bonca" }
}
```

It takes the same keys as the circuit entries in `scripts/tracks/port_ac_track.py`.

#### How a circuit is read

| Part                     | Where it comes from                                                                                                   |
| ------------------------ | --------------------------------------------------------------------------------------------------------------------- |
| Layouts                  | Folders that have an AI lane (`ai/fast_lane.ai`) or that Assetto Corsa lists. Copies of the same road are converted once |
| Course                   | The layout's AI lane. If it has none that works, another layout's lane on the same road, or the road itself, traced as a loop |
| Models                   | Those named in `models_<layout>.ini`, each where the file puts it                                                      |
| Name, place, length, author | `ui_track.json`. A circuit tagged street, hill climb or oval gets that type                                         |
| Surfaces                 | `data/surfaces.ini`: grip, whether it counts as track, sound, and pit lane                                             |
| Licence                  | `ui_track.json` and the text files in the mod                                                                        |

Special cases:

- **The course was traced from the road.** The importer warns you. Drive it once to check it.
- **The AI lane's two ends are apart.** The course becomes a run from start to finish, listed as a hill climb.
- **The AI lane runs on a surface that isn't marked as road**, such as a rallycross's dirt. It is driven as road, and the import says so.
- **The track folder has an AI lane beside its layout folders.** It counts as a layout only if it has its own `ui/ui_track.json`; otherwise it is taken for a leftover of an older version.
- **One layout fails.** It is reported, and the others are still packaged.
- **Moving objects**, such as balloons and planes, are left out, and the import says so.
- **Very large maps** are built only along their course. A course spread over more than about 8.5 × 8.5 km can't be converted, as it would need more than the 12 GB of memory the converter allows itself.

The package's id is made from the author and the circuit's name. If another mod already has that id, the folder's name is used instead, so neither replaces the other.

### Assetto Corsa cars

```bash
npm run mod -- import ac-car <car folder>
```

Give it the car's folder from `content/cars`, with its `data/` folder or `data.acd` file. **Don't rename the folder:** its name is the key that opens `data.acd`.

| Option                          | What it does                                                                                    |
| ------------------------------- | ----------------------------------------------------------------------------------------------- |
| `--base <model>`                | Chooses the game's car whose physics it starts from                                              |
| `--no-physics`                  | Leaves out the car's own physics, so it drives exactly like its base                             |
| `--skins all\|<skin,skin,…>`    | Chooses the liveries. The first one is the car's standard paint. The default is all              |
| `--id`                          | Sets the car's id in the package                                                                 |

#### How a car is read

- **Name:** from `ui/ui_car.json`.
- **Body:** the car's model. The importer finds the tyres, paint and windscreen by itself, and prints what it chose. If a choice is wrong, add a preset for the car to `scripts/cars/port_ac_car.py` ([Porting cars](PORTING-CARS.md)).
- **Liveries:** every skin, with its `preview.jpg` as its picture.
- **Sound:** the FMOD bank in `sfx/`. Without one, or without ffmpeg, the car uses its base's sound.
- **Physics:** the car's own data, applied to one of the game's cars, called its **base**. The import lists every value the game can't use.
- **Both `data/` and `data.acd`:** `data.acd` is used, as in Assetto Corsa. The folder is used only if `data.acd` can't be read.

#### How the base is chosen

The first row that fits decides:

| Car                                              | Base                                                                  |
| ------------------------------------------------ | --------------------------------------------------------------------- |
| Four-wheel drive                                 | `nissan-r32-jtcc`                                                      |
| Front-wheel drive                                | `liana` or `vw-scirocco-gtx`, by power                                 |
| Street car whose tags name no race class         | `liana` or `vw-scirocco-gtx`, by power                                 |
| Open-wheeler                                     | `f12026-car`                                                           |
| Prototype                                        | `lc-lmdh` or `mtr-496r`, by power to weight                            |
| 1990s GT racer                                   | `nissan-r33-jgtc`                                                      |
| Modern GT racer                                  | `amg-gt3`                                                              |
| Classic racer                                    | `porsche-934-rsr` with a turbo, `bmw-m1-procar` without                |
| Other road car                                   | `liana` or `vw-scirocco-gtx`, by power                                 |
| Other race car                                   | `mtr-496r` if it makes a lot of downforce for its weight, else `amg-gt3` |

The importer then test-drives the car: flat out, braking hard, and for a lap of RISE Motordrome.

- **It spins under braking or on the lap:** the brake balance is moved forward if that cures it, to 75% front at most.
- **It still doesn't drive well:** other bases that drive the same wheels are tried.
- **None works:** the car is imported anyway, on the first base's own physics.

The import says what it did in each case. If you chose the base yourself with `--base`, it stops instead. Try another base, or `--no-physics`.

#### Driver aids

At the Pro level, the car has the ABS and traction control its own data gives it:

- **Not in the car's data:** the car has none at Pro, even if its base does. A player who turns it on in another preset gets the game's general driver aid.
- **In the car's data:** the Pro level is the one closest to the data's `SLIP_RATIO_LIMIT`. Each level is a share of the slip at which the car's own tyre grips best, so a level means the same on every car.
- **At Semi-pro,** the car's own traction control works at the Pro level too, unless the base already gives more.
- **On an open-wheel base,** ABS stays off at Pro, as in the rest of that class.

#### Physics used only by the native port

The web game has no physics for these systems. The importer saves them in a separate `desktop` object in `physics.json`, which the web game ignores and librecorsa-desktop uses:

- static toe (`TOE_OUT`);
- the brake on a spinning driven wheel (`electronics.ini`, `[EDL]`), unless the base has a place for it;
- the electronic differential lock (`ctrl_single_lock.ini`);
- electronic brake balance (`ctrl_ebb.ini`);
- rear-wheel steering (`ctrl_4ws.ini`);
- the steering brake (`steer_brake_controller.ini`).

#### Locked and encrypted cars

- **Locked data:** the car keeps its own body, liveries and sound, but drives like the base that suits its `ui_car.json`. The import warns you.
- **An encrypted model:** it can't be read, so the car or circuit is refused.

### Assetto Corsa licences

The importer reads every text file in the mod, and the licence in `ui_car.json`.

| What it finds                                        | Result                                                                       |
| ---------------------------------------------------- | ---------------------------------------------------------------------------- |
| A licence that [allows sharing](#what-counts-as-shareable), and nothing against it | The package carries that licence and its full text     |
| Anything else                                        | The package is marked for personal use only, and the import quotes the words that decided it |
| Kunos's own content, or a mod made from it           | Always for personal use only, whatever the files say                          |

A package for personal use has the licence "unknown" and the note **"For personal use only: the author's permission is needed to share it"**. **Keep it on your own computer: don't share, upload or host it.**

**If a circuit's author gives you permission to share it**, add that to your `--settings` file, import again, and keep a record of the permission:

```json
{ "credit": { "license": "Used with permission" } }
```

You can also name the licence they gave, such as `"CC BY 4.0"`. Naming one that doesn't allow sharing keeps the circuit for personal use.

LibreCorsa hosts some Assetto Corsa circuits with their authors' permission. That permission is for the game and doesn't cover your copy.

## Your own circuit from Blender

1. Model the circuit as [Porting circuits](PORTING-TRACKS.md) describes. Its surfaces are named Road, Kerb, Runoff, Gravel, Grass, Wall or PitLane, and it needs a `Track_Centreline` and a `Track_Start`.
2. Export it as `.glb`.
3. Beside it, write a JSON file of the same name with its settings: name, place and credit.
4. Convert it:

```bash
npm run mod -- import blender-track path/to/circuit.glb [--settings circuit.json]
```

The package has the credit and licence from your settings.

## Licences at a glance

| Source                   | Does it convert?                                                     | May you share the package?                                            |
| ------------------------ | -------------------------------------------------------------------- | --------------------------------------------------------------------- |
| Speed Dreams             | Yes, if its licence allows sharing. With `--personal`, always         | Yes, with its credit and licence. **Not** if you used `--personal`     |
| Assetto Corsa mod        | Yes, unless its model is encrypted                                   | Only if the package names a licence that allows it                    |
| Kunos's own content      | Yes, from your own copy of the game                                  | **Never**                                                             |
| Your own Blender circuit | Yes                                                                  | Your choice                                                           |

You are responsible for what you share, whatever the importer says. A package can't carry code, so it can't harm a computer, but it can contain someone else's work.

### What counts as shareable

Speed Dreams and Assetto Corsa content is judged by the same rules. It may be shared only under one of these licences:

- **Free Art License 1.3**, also when named without a version or as an older 1.x "or later";
- **CC BY** or **CC BY-SA**, version 3.0 or 4.0;
- **CC0 1.0**;
- **GNU GPL**, version 2.0 or 3.0, "only" or "or later".

**The version must be stated.** "CC-BY" or "the GNU General Public License" alone is not enough. Other licences, such as MIT and the LGPL, don't count, because the package can't carry their texts. Neither does "public domain" without CC0 1.0.

**One problem in any file blocks sharing**, even beside a good licence:

- non-commercial or no-derivatives terms (NC, ND);
- a licence that is denied ("not under the GPL") or doubtful (marked "?" or "*");
- "Creative Commons" without saying which one;
- wording such as "all rights reserved", "personal use", "do not upload", "without my permission", "logos are property of their owners" or "ripped from" another game.

A package that may be shared carries the source's readme and licence files, and the full text of each licence (`LICENSE-<id>.txt`).

## What the converter prints

This section is for people who write tools around the converter, or who are reading a long log. The launcher follows an import by these lines:

| Line                    | Meaning                                                                           |
| ----------------------- | --------------------------------------------------------------------------------- |
| `==> <step>`            | A step begins                                                                     |
| `progress: <n>% <what>` | How far the current step is                                                        |
| `warning: <sentence>`   | A problem it worked around                                                         |
| `done: <summary>`       | The last line of a successful run, saying what it wrote                            |
| `failed: <reason>`      | The last line of a failed run, saying why                                          |

Every `npm run mod` command that does something ends with `done:` or `failed:`. If a converter stops without a reason, the error's own message is given.

Each layout's racing lines are two steps, `==> Finding the AI's racing line (F1)` and the same for `(GT3)`. Their progress never goes backwards, and stays at 99% until the line is saved. They can give four warnings:

| Warning                          | What the AI then drives                                                         |
| -------------------------------- | ------------------------------------------------------------------------------- |
| The search was cut short         | The best line found in time, perhaps a little slower                             |
| The test laps were cut short     | The best line tested in time, or the one the circuit already had                 |
| The line found was not saved     | The line it had: the new one failed the check when read back                     |
| The line could not be worked out | The line the circuit had: the optimiser stopped with an error                    |

To change the importers or write a new one, see [scripts/mods/README.md](../scripts/mods/README.md).
