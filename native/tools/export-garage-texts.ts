/**
 * Writes `native/app/qml/garage/texts.js`: the English words of the web version's Garage (`menu.garage` in
 * src/i18n/messages/en/menu.json, and the pause menu's name for it), so the port's Garage says what the web's does.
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
// The pause menu's name for it
texts.title = messages("hud.json").pauseMenu.tabs.garage;

const out = `// Written by native/tools/export-garage-texts.ts from the web version's messages: don't edit by hand
.pragma library

var texts = ${JSON.stringify(texts, null, 2)};
`;
const file = path.join(root, "native/app/qml/garage/texts.js");
writeFileSync(file, out);
console.log(file);
