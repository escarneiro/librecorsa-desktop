/**
 * What the web version reads of a settings text, for `tests/settings_test.cpp` to compare `content/player_settings`
 * with: the fields this program has (the driving view, force feedback on or off, the speed's unit), read by the web's
 * own `parsePlayerSettings` from made-up settings (whole and broken, fields of every kind, duplicate keys, other
 * fields around them) as JSON.parse reads them. From the repository's root:
 *
 *   npx tsx native/tools/settings-reference.ts > native/tests/settings_reference.json
 */
import { parsePlayerSettings } from "../../src/lib/settings/player-settings";
import { DRIVING_CAMERA_MODES } from "../../src/lib/render/camera-modes";

/** mulberry32 from a fixed seed: the texts are written out with their answers, so any repeatable chance will do */
let seed = 0x5e771295;
function within(lo: number, hi: number): number {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = seed;
  t = Math.imul(t ^ (t >>> 15), t | 1);
  t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
  return lo + (((t ^ (t >>> 14)) >>> 0) / 4294967296) * (hi - lo);
}

const COUNT = 4000;
const chance = (share: number) => within(0, 1) < share;
const pick = <T>(list: readonly T[]): T => list[Math.floor(within(0, list.length))];

/** A value of any kind, now and then the right kind */
function value(likely: readonly unknown[]): unknown {
  if (chance(0.6)) return pick(likely);
  return pick<unknown>([null, true, false, 0, -1, 1.5, 1e308, "", "on", "true", "1", [], [true], {}, { on: true }, "CHASE", " chase", "free"]);
}

const VIEWS = [...DRIVING_CAMERA_MODES, "free", "orbit", "around"];
const OTHER = { device: "wheel", keys: { shiftUp: ["KeyE"] }, hud: { preset: "blade", scale: 1 }, audio: { master: 0.8 } };

/** A settings document: the three fields or not, in their places or elsewhere, among others */
function documentOf(): unknown {
  const doc: Record<string, unknown> = chance(0.5) ? structuredClone(OTHER) : {};
  if (chance(0.7)) doc.camera = value(VIEWS);
  if (chance(0.7)) doc.wheel = chance(0.85) ? { ...(chance(0.5) ? { type: "belt_gear", ffbGain: 1 } : {}), ...(chance(0.8) ? { ffbEnabled: value([true, false]) } : {}) } : value([]);
  if (chance(0.7)) {
    const units = chance(0.85) ? { ...(chance(0.8) ? { speed: value(["kmh", "mph"]) } : {}), temperature: "c" } : value([]);
    doc.ui = chance(0.85) ? { ...(chance(0.8) ? { units } : {}), scale: 1 } : value([]);
  }
  // The fields where they don't belong: nothing reads them there
  if (chance(0.1)) doc.ffbEnabled = true;
  if (chance(0.1)) doc.speed = "mph";
  if (chance(0.05)) return value([doc]);
  return doc;
}

/** Its text: JSON.stringify's, or written by hand (spaces, a key twice, cut short, not JSON at all) */
function textOf(doc: unknown): string {
  const text = JSON.stringify(doc, null, chance(0.5) ? 2 : undefined) ?? "null";
  const way = within(0, 1);
  if (way < 0.05) return text.slice(0, Math.floor(within(0, text.length)));
  if (way < 0.1 && text.startsWith("{") && text.length > 2) {
    // A key twice: JSON.parse keeps the last
    const again = pick(['"camera":"cockpit"', '"camera":"nose"', '"wheel":{"ffbEnabled":true}', '"ui":{"units":{"speed":"mph"}}', '"camera":null']);
    return chance(0.5) ? `{${again},${text.slice(1)}` : `${text.slice(0, -1)},${again}}`;
  }
  if (way < 0.12) return pick(["", " ", "undefined", "{", "}", "{'camera':'chase'}", "{camera:\"chase\"}", "[1,2", "nul", "{\"camera\":\"chase\",}"]);
  if (way < 0.15) return ` \n\t${text}\r\n `;
  return text;
}

const cases: { text: string; camera: string | null; ffbEnabled: boolean; speedUnit: string }[] = [];
for (let i = 0; i < COUNT; i++) {
  const text = textOf(documentOf());
  let raw: unknown = undefined;
  try {
    raw = JSON.parse(text);
  } catch {
    // As loadPlayerSettings: the defaults
  }
  const s = parsePlayerSettings(raw);
  cases.push({ text, camera: s.camera, ffbEnabled: s.wheel.ffbEnabled, speedUnit: s.ui.units.speed });
}
console.log(JSON.stringify({ tool: `settings-reference.ts with Node ${process.versions.node}`, drivingViews: DRIVING_CAMERA_MODES, cases }, null, 1));
