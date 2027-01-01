# Mod tools

This folder holds the command-line tool behind `npm run mod`. It turns content from other games into **mod packages**,
and checks, zips and lists those packages.

**This page is for people changing the tools.** If you only want to use them:

- To convert a car or circuit from another game, read [Importing mods](../../docs/importing-mods.md).
- To make a package yourself, or look up the package format, read [Making mods](../../docs/modding.md).

## Words used here

| Word         | Meaning                                                                                                      |
| ------------ | ------------------------------------------------------------------------------------------------------------ |
| Package      | A folder with a `mod.json` and the files it names: circuits, cars or liveries. It is shared as a zip.          |
| Source       | The original content being converted, such as an Assetto Corsa car folder.                                     |
| Converter    | A script, mostly Python, that turns a source into files the game can read. In `scripts/tracks/` and `scripts/cars/`. |
| Importer     | A file in `importers/` that runs the converter for one kind of source, then packages the result.               |
| Packager     | `packageCircuit` or `packageCar`, in `lib/`. It copies converted files into a package and writes `mod.json`.   |
| Working copy | The converter's output before it is packaged. It is deleted afterwards.                                       |

## Commands

Run each as `npm run mod -- <command>`. Add `--help` to see its options.

| Command                    | What it does                                                                                     |
| -------------------------- | ------------------------------------------------------------------------------------------------ |
| `check <folder>`           | Checks a package by the game's own rules, and prints its content hash                             |
| `pack <folder> [out.zip]`  | Checks a package, then zips it                                                                    |
| `inspect <folder>`         | Says whether an Assetto Corsa car or circuit will convert, without converting it                  |
| `import`                   | Lists the importers                                                                               |
| `import <name> …`          | Converts a source and packages it                                                                 |
| `from-circuit <built id>`  | Packages a circuit already built in `public/tracks/`                                              |
| `from-car <spec.json>`     | Packages a car already converted, as described in a JSON file (`CarPackageOptions` in `lib/car-package.ts`) |
| `index [mods folder]`      | Rewrites `_index.json`, the dev server's list of packages (default folder: `public/mods`)         |
| `catalogue <folder>`       | Lists a folder of zips in a file that the game's Mods panel can read ([details](#catalogues))     |

## How an import works

```
source  →  converter  →  working copy  →  packager  →  package in public/mods/
```

### 1. Convert

**Circuits** are built into `public/tracks/<working id>/`:

- Assetto Corsa circuits use `scripts/tracks/port_ac_track.py`. All others use `scripts/tracks/build_blender_track.py`.
- Always pass `--no-register`. The builder then writes the circuit's details to `circuit.json` beside its files, and
  leaves the game's own circuit list alone.

**Cars** become a GLB model laid out the way the game expects. See [PORTING-CARS.md](../../docs/PORTING-CARS.md).

An Assetto Corsa circuit needs no entry in the porter's `AC_TRACKS` table. Given a new id and `--src <mod folder>`, the
porter works out the settings from the mod itself (`scripts/tracks/ac_mod_entry.py`). To see those settings without
building, use `--entry-only <file>` for one layout or `--entries-only <file>` for all of them.

### 2. Package

`packageCircuit` or `packageCar` then:

1. checks every id and path, before writing or deleting anything: nothing may lie outside the package or be a symbolic link;
2. copies only the files the package needs;
3. changes the game's URLs into paths inside the package;
4. writes `mod.json`;
5. checks the finished package by the game's own rules.

### 3. Clean up

The working copy is deleted, unless `--keep-build` was given. The importer returns the package's folder. If that is in
`public/mods/`, the tool also updates `_index.json`, so the dev server lists the package at once.

## Adding an importer

Start from `importers/blender-track.ts`, the smallest one.

1. **Create `importers/<name>.ts`.** The tool finds it by its file name, so there is nothing to register.
2. **Default-export an `Importer`** (`lib/importer.ts`), which has:
   - `summary`: one line saying what it converts;
   - `usage`: its arguments and options, for `--help`;
   - `run(argv)`: converts, calls a packager and returns the package's folder.
3. **Read the arguments with `parseImportArgs`.** It adds the options every importer shares, such as `--name`, `--out`
   and `--keep-build`.
4. **Put new conversion code beside the existing converters**, not in this folder:
   - circuits: `scripts/tracks/extract_<source>_track.py`
   - cars: `scripts/cars/port_<source>_car.py`
5. **Handle the credit and licence** as described [below](#licences).
6. **Test a car that has its own physics** before packaging it. For a Speed Dreams car, `fitAero` scales its aero to
   match the source's downforce and drag, then `driveSanity` drives it to catch one that spins, crawls or can't stop.
7. **Keep downloads in `scripts/mods/.cache/<source>/`**, which git ignores. Always download a fixed, pinned revision.
8. **Add a test suite**, `scripts/verify/verify-<name>.ts`, that converts a small sample and skips itself when the sample
   is missing. Run it with `npm run verify -- <name>`.
9. **If the importer starts another TypeScript or JavaScript file as a separate process**, add that file to `TOOLS` in
   `launcher/converter/build.mjs`. Otherwise it works in a clone, but not in the launcher or the desktop game.

## Licences

A converted package may be passed from player to player, so an importer must find out whether the source allows that.
**All licence decisions are made in `lib/licences.ts`.** Don't write licence checks anywhere else.

### What can be shared

A source can be shared only when both are true:

- It names a licence whose full text is in `licences/`, **with its version**. "CC BY 4.0" counts; "CC BY" does not. The
  one exception is the Free Art License, which Speed Dreams names without a version.
- Nothing in any of its statements puts that in doubt. One problem anywhere blocks sharing. Problems include
  non-commercial or no-derivatives terms, "not under the GPL", a "?" or "\*" after the licence, a licence we have no
  text for, and restrictive wording such as "all rights reserved".

### What each importer does when sharing isn't allowed

| Source        | Result                                                                                                      |
| ------------- | ----------------------------------------------------------------------------------------------------------- |
| Speed Dreams  | Refuses, and says why. With `--personal` it converts anyway and marks the package for personal use only.      |
| Assetto Corsa | Always converts, and marks the package for personal use only. Most of these mods can't be shared.             |

For a Speed Dreams source with no statement file of its own, the licence in Speed Dreams' asset database is accepted,
but only for a copy downloaded at the pinned revision (`pinnedCircuit`, `pinnedCar`). `circuitLicence` in
`importers/sd-track.ts` shows the whole decision.

For an Assetto Corsa source, a licence given in the modder's own settings counts as well as the mod's statements.

### Functions to use

| Function                               | What it does                                                                                      |
| -------------------------------------- | ------------------------------------------------------------------------------------------------- |
| `statementFiles(folder)`               | Finds and reads the readme, licence, copyright, credits and author files                           |
| `readLicenceText`, `readLicenceEntry`  | Read a free-text statement, or a single licence field such as the one in `ui_car.json`             |
| `creditLicence(reading)`               | Gives the licence fields for the package's credit: the licence, or "unknown" and the personal-use note |
| `licenceTextFiles(reading)`            | Lists the licence texts to put in the package, as `LICENSE-<id>.txt`; none if it can't be shared    |

The two readers return a *reading*: `{ licences, problems, holders }`, where `holders` are the copyright holders.

Build the package's credit with `packageCredit` (`lib/manifest-file.ts`), which drops links that aren't https. Add the
source's own statements and the licence texts to the package through the packager's `extraFiles` option.

If the reader gets a real statement wrong, add that statement as a case in `scripts/verify/verify-licences.ts`.

## Catalogues

A catalogue is a JSON file listing packages that players can install from the game's Mods panel.

```bash
npm run mod -- catalogue <folder of zips> [--base-url <url>] [--out <file>]
```

- **Checks:** every zip is opened with the game's own zip reader and checked as `check` does. If any zip fails, nothing
  is written.
- **Contents:** each package is listed with its size, SHA-256 and content hash.
- **Links:** each link is `--base-url` followed by the zip's file name. Without `--base-url` it is the file name alone,
  so the catalogue must stay beside the zips.
- **Previews:** a picture with the same name as a zip (`.webp`, `.png` or `.jpg`) becomes its preview.

The file's format, and where the game looks for catalogues, are in
[Making mods](../../docs/modding.md#sharing-packages-through-a-catalogue).

## Where things are

The game's own package code is in `src/lib/mods/`: the `mod.json` rules, the zip reader, the store and the loader. The
tools import it instead of repeating it, so a package that passes here is one the game accepts.

| File                                  | Purpose                                                                                       |
| ------------------------------------- | --------------------------------------------------------------------------------------------- |
| `mod-tool.ts`                         | The `npm run mod` commands                                                                     |
| `inspect.ts`                          | The `inspect` command                                                                          |
| `importers/<name>.ts`                 | One importer for each kind of source                                                           |
| `importers/sd-track.circuits.json`    | Speed Dreams' circuits, each download pinned by its SHA-256                                    |
| `licences/`                           | Full texts of the licences that content may be shared under                                    |
| **Importing**                         |                                                                                               |
| `lib/importer.ts`                     | The `Importer` type and the options importers share                                            |
| `lib/toolchain.ts`                    | Runs the Python converters (with uv) and TypeScript ones (with tsx)                            |
| `lib/circuit-build.ts`                | Default settings for building a mod circuit, and the check of its AI lines                     |
| `lib/aero-fit.ts`                     | `fitAero`: matches a converted car's downforce and drag to its source's                        |
| `lib/car-sanity.ts`                   | `driveSanity`: test-drives a converted car on a straight, under braking and for a lap          |
| `lib/licences.ts`                     | Reads licences and decides what can be shared                                                  |
| `lib/sd-fetch.ts`                     | Downloads Speed Dreams content and checks it against its pins (cars: `scripts/cars/speed-dreams-cars.json`) |
| **Packaging**                         |                                                                                               |
| `lib/circuit-package.ts`              | `packageCircuit`                                                                               |
| `lib/car-package.ts`                  | `packageCar`                                                                                   |
| `lib/manifest-file.ts`                | Reads and writes `mod.json`; makes ids and credits                                             |
| `lib/package-paths.ts`                | Checks ids and paths before anything is written or deleted                                     |
| **Checking and listing**              |                                                                                               |
| `lib/package-check.ts`                | Checks a package and works out its content hash                                                |
| `lib/zip-writer.ts`                   | Writes the zip for `pack`                                                                      |
| `lib/mods-index.ts`                   | Writes `_index.json`                                                                           |
| `lib/catalogue.ts`                    | Builds a catalogue                                                                             |
