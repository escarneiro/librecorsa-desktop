/**
 * Writes `native/app/qml/garage/texts.js`: the English words of the web version's Garage (`menu.garage` in
 * src/i18n/messages/en/menu.json, `game.setupShare` for a shared setup's summary, and the pause menu's name for it), so the port's Garage says what the web's does.
 * Their plurals are English ones (`{n, plural, other {# setups}}`): each is written as its one form, with `{n}` for
 * `#`. The setup sheet's own words (rows, hints, values) come with the car's file (tools/garage-tables.ts). From the
 * repository's root:
 *
 *     npx tsx native/tools/export-garage-texts.ts
 */
import { readFileSync, writeFileSync } from "node:fs";
import path from "node:path";

const root = path.resolve(import.meta.dirname, "../..");
const messages = (file: string) => JSON.parse(readFileSync(path.join(root, "src/i18n/messages/en", file), "utf8"));

/** `{n, plural, other {# things}}` as `{n} things`; the port shows English, which has only that form here */
function plainPlural(text: string): string {
  return text.replace(/\{(\w+), plural, other \{([^{}]*)\}\}/g, (_, name: string, form: string) => form.replaceAll("#", `{${name}}`));
}

const garage = messages("menu.json").garage as Record<string, string>;
const texts: Record<string, string> = {};
for (const [key, value] of Object.entries(garage)) {
  const plain = plainPlural(value);
  if (/plural|select/.test(plain)) throw new Error(`menu.garage.${key}: a form this tool doesn't write`);
  texts[key] = plain;
}
// The note on a car without a livery to choose (the web's `FACTORY_LIVERY_NOTE`)
const registry = readFileSync(path.join(root, "src/lib/cars/car-registry.ts"), "utf8");
const liveryNote = /export const FACTORY_LIVERY_NOTE = "([^"]*)";/.exec(registry);
if (!liveryNote) throw new Error("FACTORY_LIVERY_NOTE not found");
texts.factoryLivery = liveryNote[1];
// The summary of a shared setup (`summarizeSharedSetup`, game.setupShare): a plural with one and other written as
// `chassisChange` and `chassisChanges`
const share = messages("game.json").setupShare as Record<string, string>;
for (const [key, value] of Object.entries(share)) {
  const forms = /^\{(\w+), plural, one \{([^{}]*)\} other \{([^{}]*)\}\}$/.exec(value);
  if (forms) {
    texts[`share.${key.replace(/s$/, "")}`] = forms[2].replaceAll("#", `{${forms[1]}}`);
    texts[`share.${key}`] = forms[3].replaceAll("#", `{${forms[1]}}`);
  } else if (/plural|select/.test(value)) {
    throw new Error(`game.setupShare.${key}: a form this tool doesn't write`);
  } else {
    texts[`share.${key}`] = value;
  }
}
// The port's own: a browser downloads and picks files for the web, the desktop version names the folder
Object.assign(texts, {
  "port.exportedTo": "Exported {file} to {folder}",
  "port.exportFailed": "Could not write {path}",
  "port.filesTitle": "Setup files",
  "port.filesHint": "The .json files in your Downloads, Documents and Desktop folders, newest first",
  "port.noFiles": "No .json files in your Downloads, Documents or Desktop folders",
});
// The live tyres card's words (TyreBrakeGrid, hud.tyreBrakeWidget): the corners, the tread strips, the conditions, the
// window. Its tooltips are left out
const widget = messages("hud.json").tyreBrakeWidget;
for (const [key, value] of Object.entries({ ...widget.corner, ...widget.tread, ...widget.condition }))
  if (!/[Tt]itle$/.test(key)) texts[`tyres.${key}`] = value as string;
texts["tyres.window"] = widget.window;
// The compounds by name (`COMPOUNDS`)
for (const [key, value] of Object.entries(messages("common.json").compounds.name as Record<string, string>)) texts[`compound.${key}`] = value;
// The pause menu's name for it
texts.title = messages("hud.json").pauseMenu.tabs.garage;

const out = `// Written by native/tools/export-garage-texts.ts from the web version's messages: don't edit by hand
.pragma library

var texts = ${JSON.stringify(texts, null, 2)};
`;
const file = path.join(root, "native/app/qml/garage/texts.js");
writeFileSync(file, out);
console.log(file);
