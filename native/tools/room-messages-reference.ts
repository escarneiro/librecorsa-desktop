/**
 * A room's messages as the web version checks them: made-up ones of every kind, and the same with values changed for
 * others, left out, of another type or too long; grids, and which cars a room lets in. For `tests/room_messages_test.cpp`.
 * From the repository's root:
 *
 *   npx tsx native/tools/room-messages-reference.ts > native/tests/room_messages_reference.json
 *
 * With WIDE=1 many more, too many to keep: read by the test with LCD_ROOM_MESSAGES_REFERENCE=FILE
 */
import { cleanNumber, cleanTeam } from "../../src/lib/net/entry-list";
import {
  buildRaceGrid, cleanMessage, isVehicleAllowed, isVehicleRestricted, MP_GRID_ORDERS, sanitizeControl, sanitizeLobbySettings, sortQualifyingTimes,
  startTypeForClass, STEWARD_CALL_KINDS, STEWARD_REASONS, vehicleClassOf,
} from "../../src/lib/net/wire";
import { VEHICLE_MODEL_IDS } from "../../src/types/f1";

const wide = Boolean(process.env.WIDE);
let state = 0x7654321;
const rnd = (): number => {
  state = (state + 0x6d2b79f5) | 0;
  let t = Math.imul(state ^ (state >>> 15), 1 | state);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const from = (lo: number, hi: number) => lo + rnd() * (hi - lo);
const int = (lo: number, hi: number) => Math.floor(from(lo, hi + 1));
const one = <T>(xs: readonly T[]): T => xs[int(0, xs.length - 1)];
const maybe = <T>(p: number, f: () => T): T | undefined => (rnd() < p ? f() : undefined);
const many = <T>(lo: number, hi: number, f: (i: number) => T): T[] => Array.from({ length: int(lo, hi) }, (_, i) => f(i));

type Any = Record<string, unknown>;
const NAMES = ["Éric", "Apex Falcon 27", "山田 太郎", "👩‍🚀👩‍🚀👩‍🚀👩‍🚀👩‍🚀👩‍🚀", "<b>x</b>", "", "a\tb", "Alain Prost", "Alan Prost", "Bob", "0123456789abcdefgh"];
const PEERS = ["peer_a", "peer_b", "peer_c", "host-1", "bot_1", "bot_22", "x y", "", "p".repeat(70), "é", "peer_d", "peer_e"];
const TRACKS = ["test_pad", "mod:kunos.imola/imola", "mod:a.b/c", "x".repeat(70), "", "<i>"];
const peer = () => one(rnd() < 0.85 ? PEERS.slice(0, 4) : PEERS);
const id = () => one(["r1", "race-ü", "i".repeat(40), ""]);
const car = () => one([...VEHICLE_MODEL_IDS, "vf26", "tractor"] as string[]);
const colour = () => (rnd() < 0.8 ? `#${int(0, 0xffffff).toString(16).padStart(6, "0")}` : one(["red", "#12345"]));
const code = () => one(["HAM", "VER", "HAM", "", "é1", "12", "APE"]);
const klass = () => one(["any", "f1", "gt3", "hypercar", "proto", "stock", "classic", "road", "fs", "lmp"]);
const weather = () => one(["clear", "overcast", "light_rain", "heavy_rain", "drying", "dynamic", "snow"]);
const day = () => one(["dawn", "morning", "noon", "midday", "afternoon", "golden_hour", "dusk", "night", "tea"]);
const HASH = "0123456789abcdef".repeat(4);

const rules = (): Any => ({
  preset: one(["classic", "auto", "open_wheel", "endurance_sprint", "x"]), trackLimits: one(["auto", "off", "on"]), penalties: maybe(0.7, () => rnd() < 0.5),
  damage: maybe(0.7, () => one(["off", "reduced", "full", "x"])), stewards: maybe(0.6, () => rnd() < 0.6), racingLine: maybe(0.6, () => one(["player", "off", "zones", "all"])),
  pitStops: maybe(0.6, () => one([0, 1, 2, 3, 1.5])),
});
const conditions = (): Any => ({
  weather: maybe(0.9, weather), timeOfDay: maybe(0.9, day), timeScale: maybe(0.9, () => one([0, 1, 5, 15, 60, 119.4, 1e6, -4])), seed: maybe(0.9, () => one([1, 77.5, 2e6, -3])),
  weatherNodes: maybe(0.4, () => many(1, 9, () => rnd() < 0.05 ? null : ({
    sky: one(["clear", "light_clouds", "partially_cloudy", "mostly_cloudy", "overcast", "cloudy_drizzle", "cloudy_light_rain", "overcast_light_rain", "overcast_rain", "overcast_heavy_rain", "overcast_storm", "fog"]),
    rainChance: maybe(0.8, () => from(-10, 120)), temperatureC: maybe(0.8, () => from(-10, 60)), humidityPct: maybe(0.8, () => from(-10, 120)), windSpeedKmh: maybe(0.8, () => from(-5, 130)),
    windDirectionOctant: maybe(0.8, () => one([0, 3, 7, 8, -1, 15.6, -9.5])),
  }))),
  weatherDurationS: maybe(0.4, () => one([100, 300, 1800, 1e6])), surfacePreset: maybe(0.4, () => one(["green", "light", "medium", "natural", "heavy", "saturated", "wet"])),
  surfaceTimeScale: maybe(0.4, () => one([0, 0.5, 1, 2, 5, 3])),
});
const weatherSync = (): Any => ({
  conditions: maybe(0.9, conditions), clockH: from(-1, 25), weatherS: from(-10, 5000), cloud: from(-0.2, 1.2), rain: from(-0.2, 1.2), waterMm: from(-1, 11), trackTempC: from(-30, 90),
  lineWater: maybe(0.3, () => Array.from({ length: rnd() < 0.8 ? 64 : 63 }, () => from(-0.1, 1.1))),
});
const settings = (): Any => ({
  trackId: one(TRACKS), laps: one([1, 5, 99, 100, 2.5, 0]), raceMinutes: maybe(0.3, () => one([5, 30, 90, 91, 4, 10.5])), collisions: one(["on", "ghost_lap1", "off", "protected", "x"]), carClass: klass(),
  vehicle: maybe(0.3, car), weather: maybe(0.6, weather), timeOfDay: maybe(0.6, day), timeScale: maybe(0.6, () => one([0, 1, 5, 15, 60, 33.3, 121])), startType: maybe(0.6, () => one(["standing", "rolling", "x"])),
  manualStart: maybe(0.5, () => rnd() < 0.5), gridOrder: maybe(0.6, () => one([...MP_GRID_ORDERS, "x"])), rules: maybe(0.7, rules), qualifyingMinutes: maybe(0.7, () => one([0, 3, 5, 10, 4])),
  trackMod: maybe(0.6, () => ({ packageId: one(["kunos.imola", "a.b", "A.b", "a", "a.b.c", `${"a".repeat(16)}.${"b".repeat(24)}`, `${"a".repeat(17)}.b`, "_a.b"]), name: one(["Imola", "", "n".repeat(90)]), version: one(["1.0", "v".repeat(40)]), hash: one([HASH, HASH, HASH, HASH.toUpperCase(), "ab"]) })),
  aiDrivers: maybe(0.5, () => one([0, 3, 6, 9, 2.7, -2, 2000])), aiSkill: maybe(0.5, () => one([0, 82.5, 100, 140, -5])), watchDelayS: maybe(0.5, () => one([0, 15, 30, 60, 45])),
});
const times = () => many(0, 5, () => ({ peer: peer(), ms: one([null, 81234.5, 9999, 10000, 1e7, 2e7]) }));
const start = (): Any => ({
  ...settings(), trackMod: undefined, id: id(), lightsStartHostMs: from(-1e6, 1e9), holdMs: one([0, 800.5, 5000, 5001]), grid: many(0, 40, () => (rnd() < 0.05 ? 3 : peer())),
  qualifying: maybe(0.5, times), ghostedPeers: maybe(0.4, () => many(0, 5, peer)), probationPeers: maybe(0.4, () => many(0, 5, peer)),
});
const flag = (): Any => ({ id: id(), kind: one(["green", "fcy", "vsc", "red", "chequered", "blue"]), n: one([1, 2.4, 0, 1e4]), atS: from(-70, 5000), limitKmh: maybe(0.7, () => one([60, 80.6, 10, 300])), laps: maybe(0.5, () => one([3, 1000, 2.5])), greenAtS: maybe(0.5, () => from(0, 900)) });
const lobby = (): Any => ({
  hostId: one(["host-1", "h".repeat(70)]), settings: maybe(0.95, settings), roomKind: maybe(0.7, () => one(["private", "private", "public", "x"])), weather: maybe(0.5, weatherSync), proto: maybe(0.8, () => one([7, 6, 7.5, -1])), sim: maybe(0.8, () => one([12, 1e7])),
  players: many(0, 8, (i) => ({
    peerId: rnd() < 0.9 ? `peer_${i}` : peer(), name: maybe(0.9, () => one(NAMES)), code: maybe(0.9, code), color: colour(), vehicle: maybe(0.8, car), trackId: maybe(0.8, () => one(TRACKS)), ready: rnd() < 0.5, isHost: i === 0, sr: maybe(0.3, () => from(-5, 110)),
    spectator: maybe(0.2, () => true), director: maybe(0.2, () => true), number: maybe(0.5, () => one(["07", " #7 ", 7, 123, "1234", "a", 1.5, "", "#", "##1"])), team: maybe(0.5, () => one(["Scuderia  Ferrari ", "<x>", "", "\u00a0Lotus\ufeff ", "t".repeat(40), "a b".repeat(20)])),
  })),
  race: maybe(0.4, () => (rnd() < 0.2 ? null : start())), session: maybe(0.5, () => ({ phase: one(["lobby", "qualifying", "racing", "x"]), id: id(), minutes: maybe(0.6, () => one([3, 5, 10, 7])), endsAtHostMs: maybe(0.6, () => from(0, 1e9)), times: maybe(0.6, times) })),
  split: maybe(0.2, () => one([1, 2.6, 100])), seats: maybe(0.2, () => one([16, 0, 65])), raceFlag: maybe(0.4, flag), startingInMs: maybe(0.3, () => one([0, 4999.6, 70000, 1e13])),
  ai: maybe(0.5, () => many(0, 14, (i) => ({ id: rnd() < 0.8 ? `bot_${i}` : one(["bot_", "bot_123456789", "peer_a", "bot_a-b", "bot_0"]), name: maybe(0.9, () => one(NAMES)), code: maybe(0.9, code), color: colour(), vehicle: maybe(0.8, car), liveryId: maybe(0.5, () => one(["white", "mod:x", "", "l".repeat(40)])), out: maybe(0.3, () => rnd() < 0.7) }))),
});
const row = (i: number): Any => ({ peer: `peer_${i}`, position: i + 1, timeS: one([null, 512.25, 0]), penaltyS: maybe(0.8, () => one([0, 5, 700])), laps: int(0, 9), bestLapMs: one([null, 80123, 0.5]), dnf: rnd() < 0.2, dq: maybe(0.2, () => true), grid: int(1, 20) });
const WORDS = ["Box this lap", "", "  a \u200b\n b\u202e ", "w".repeat(100), `${"w".repeat(79)}🏁`, "\u00a0"];
const call = (): Any => ({
  n: one([1, 7, 0, 2.5]), kind: one(STEWARD_CALL_KINDS), reason: one(STEWARD_REASONS), peer: peer(), atS: from(-70, 9000), other: maybe(0.4, peer), seconds: maybe(0.5, () => one([5, 600, 601, 2.5])), ghostS: maybe(0.3, () => 20), ghostUntilS: maybe(0.3, () => from(-70, 100)),
  next: maybe(0.3, () => one(["pits", "removed", "dq"])), inS: maybe(0.3, () => 12.5), withinLaps: maybe(0.3, () => one([3, 2.6, 21])), clears: maybe(0.3, () => one([2, 2.5])), text: maybe(0.5, () => one(WORDS)), all: maybe(0.3, () => true),
});
const MADE: Record<string, () => Any> = {
  hello: () => ({ name: maybe(0.9, () => one(NAMES)), code: maybe(0.9, code), color: colour(), vehicle: maybe(0.8, car), trackId: maybe(0.8, () => one(TRACKS)), proto: 7, sim: maybe(0.8, () => 12), ai: maybe(0.5, () => true), aiMax: maybe(0.5, () => one([6, 2.5, -1, 90, -0.5, 1e9])), timed: maybe(0.5, () => true), watch: maybe(0.3, () => true) }),
  refuse: () => ({ reason: one(["version", "car_class", "kicked", "x"]), carClass: maybe(0.6, klass), vehicle: maybe(0.6, car) }),
  ping: () => ({ t0: one([5.5, 1e16, -1e15]) }),
  pong: () => ({ t0: from(0, 1e6), now: one([1, null, 2e15, 77.125]) }),
  lobby: () => ({ lobby: lobby() }),
  ready: () => ({ ready: one([true, false, 1]) }),
  start: () => ({ start: start() }),
  abort: () => ({ id: id() }),
  finish: () => ({ id: id(), timeS: one([512.5, 0, 1e6]), penaltyS: one([0, 5, 601]), laps: one([5, 100, 2.5]), bestLapMs: one([null, 80000, 0]), dq: maybe(0.3, () => true), tl: maybe(0.5, () => one([0, 3, 1.5])) }),
  result: () => ({ id: id(), final: rnd() < 0.5, rows: many(0, rnd() < 0.1 ? 40 : 8, row) }),
  identify: () => ({ driverKey: one(["k".repeat(32), "k".repeat(31), "k".repeat(128), "k".repeat(129), `${"k".repeat(40)}!`]) }),
  quali_lap: () => ({ id: id(), bestLapMs: one([10000, 9999.9, 81234.5, 1e8]) }),
  contact: () => ({ id: id(), other: peer(), t: from(0, 1e9), closing: one([0, 3.75, 200, 201, -1]) }),
  steward: () => ({ id: id(), call: call(), replay: maybe(0.3, () => true) }),
  director: () => ({ id: id(), peer: peer(), action: { kind: one(["warning", "drive_through", "pits", "dq", "time_penalty", "stop_go", "clear", "message", "ghost"]), seconds: maybe(0.8, () => one([5, 0, 61.4, 500, -3])), n: maybe(0.5, () => one([4, 1.5])), text: maybe(0.8, () => one(WORDS)), all: maybe(0.4, () => true) } }),
  race_flag: () => ({ id: id(), flag: { kind: one(["green", "fcy", "vsc", "red", "chequered", "x"]), limitKmh: maybe(0.7, () => one([60, 80.6, 10, 300])) } }),
  flag_penalty: () => ({ id: id(), n: one([1, 1e4, 1e4 + 1, 1.5]), why: one(["fcy", "vsc", "red", "pass", "x"]) }),
  rejoin: () => ({ id: id() }),
  resume: () => ({ id: id(), car: maybe(0.85, () => ({ dist: one([1234.5, -2e4]), laps: many(0, 6, () => one([null, 81234.5, 82000, -1])), best: one([null, 80000.4, 2e7]), pen: one([0, 5]), serve: many(0, 3, () => ({ n: int(1, 9), laps: one([0, 2, 101, 1.5]) })), stops: maybe(0.5, () => one([0, 1, 2.6, 11])) })) }),
};

const JUNK: unknown[] = [null, true, false, 0, -1, 1.5, 1e308, "", "x", "7", [], {}, [1, 2], { id: "r1" }, "é".repeat(50), "\ud83c", [null], -0];
/** Another value somewhere in it, or none, or one more */
function broken(v: unknown): unknown {
  if (v && typeof v === "object" && rnd() < 0.85) {
    const keys = Object.keys(v);
    if (keys.length) {
      const k = one(keys);
      const out = (Array.isArray(v) ? [...v] : { ...v }) as Any;
      if (rnd() < 0.15 && !Array.isArray(v)) delete out[k];
      else out[k] = broken(out[k]);
      return out;
    }
  }
  return one(JUNK);
}

const tidy = (s: string) => s.replace(/\\ud[89ab][0-9a-f]{2}/g, "\ufffd").replace(/\\ud[c-f][0-9a-f]{2}/g, "\ufffd");
const said = (m: unknown): string | null => {
  if (m === null) return null;
  // A record of no stop at all: written as none here
  const c = (m as { car?: { stops?: number } }).car;
  if (c && c.stops === 0) delete c.stops;
  return tidy(JSON.stringify(m));
};
const messages: [string, string | null][] = [];
for (const [type, make] of Object.entries(MADE)) {
  const n = (type === "lobby" || type === "start" ? 80 : ["steward", "director", "resume", "finish"].includes(type) ? 90 : 25) * (wide ? 200 : 1);
  for (let i = 0; i < n; i++) {
    let m: unknown = { type, ...make() };
    for (let k = i % 3; k > 0; k--) m = broken(m);
    const text = JSON.stringify(m);
    messages.push([text, said(sanitizeControl(JSON.parse(text)))]);
  }
}
// At each limit, and just past it
{
  const past = (x: number) => [x, x * 1.02 + 0.001, x * 0.98];
  const add = (m: Any) => { const text = JSON.stringify(m); messages.push([text, said(sanitizeControl(JSON.parse(text)))]); };
  for (const x of [...past(1e15), ...past(-1e15)]) add({ type: "ping", t0: x });
  for (const x of past(1e6)) add({ type: "finish", id: "r", timeS: x, penaltyS: 0, laps: 0, bestLapMs: null });
  for (const x of past(1e7)) add({ type: "finish", id: "r", timeS: 1, penaltyS: 0, laps: 0, bestLapMs: x });
  for (const x of [0, 1, 1e6, 1e6 + 1]) add({ type: "hello", name: "x", proto: x, sim: x });
  const car = { dist: 0, laps: [0, 1e7], best: 0, pen: 0, serve: [] as unknown[], stops: 1 };
  for (const n of [500, 501]) add({ type: "resume", id: "r", car: { ...car, laps: Array(n).fill(null) } });
  for (const n of [20, 21]) add({ type: "resume", id: "r", car: { ...car, serve: Array(n).fill({ n: 1, laps: 1 }) } });
  for (const action of [{ kind: "clear" }, { kind: "clear", n: 4 }, { kind: "message", text: "Box this lap" }, { kind: "message", text: "Slow", all: true }, { kind: "message", text: " " }])
    add({ type: "director", id: "r", peer: "peer_a", action });
  for (const n of [31, 32, 128, 129]) add({ type: "identify", driverKey: "k".repeat(n) });
  const settingsOf = (st: Any) => add({ type: "lobby", lobby: { hostId: "h", players: [], settings: st } });
  for (const q of [10, 11]) settingsOf({ qualifyingMinutes: q });
  for (const p of ["a.b", `${"a".repeat(16)}.b`, `${"a".repeat(17)}.b`, `a.${"b".repeat(24)}`, `a.${"b".repeat(25)}`, "-a.b", "a._b", "a.b", ".b", "a."])
    for (const hash of [HASH, HASH + "0", HASH.slice(1)]) settingsOf({ trackId: `mod:${p}/x`, trackMod: { packageId: p, hash } });
  for (const ids of [["bot_1", "bot_2", "bot_3", "bot_4", "bot_5", "bot_6", "bot_7"], ["bot_12345678", "bot_123456789", "bot_", "bot_!"]]) {
    add({ type: "start", start: { id: "r", lightsStartHostMs: 0, holdMs: 0, laps: 1, grid: ids } });
    add({ type: "lobby", lobby: { hostId: "h", players: [], ai: ids.map((id) => ({ id })) } });
  }
  add({ type: "lobby", lobby: { hostId: "h", players: [], ai: [...Array(11).fill({ id: "x" }), { id: "bot_1" }, { id: "bot_2" }] } });
  const sync = { clockH: 1, weatherS: 1, cloud: 0, rain: 0, waterMm: 0, trackTempC: 20 };
  for (const x of [0, 0.5, 1, 2, 5, 1.1, 4]) add({ type: "lobby", lobby: { hostId: "h", players: [], weather: { ...sync, conditions: { surfaceTimeScale: x } } } });
  for (const x of [-17, -8, -1, 7, 8, 9, 16]) add({ type: "lobby", lobby: { hostId: "h", players: [], weather: { ...sync, conditions: { weatherNodes: [{ windDirectionOctant: x }, { sky: "fog" }] } } } });
}
for (const text of ["null", "[]", "3", "{}", '{"type":7}', '{"type":"toString"}', '{"type":["ping"],"t0":1}', "[1", '{"type":"ping","t0":1e999}', '{"type":"ping","t0":1,"t0":2}'])
  messages.push([text, (() => { try { return said(sanitizeControl(JSON.parse(text))); } catch { return null; } })()]);

const lobbySettings = Array.from({ length: wide ? 4000 : 40 }, () => {
  const text = JSON.stringify(rnd() < 0.7 ? settings() : broken(settings()));
  const kind = one([undefined, "private", "public"] as const);
  return [text, kind ?? null, said(sanitizeLobbySettings(JSON.parse(text), kind))];
});

const grids = Array.from({ length: wide ? 20000 : 80 }, () => {
  const peers = many(0, 9, () => `p${int(0, 11)}`);
  const laps = maybe(0.6, () => peers.concat("other").filter(() => rnd() < 0.7).map((p) => [p, one([null, 80000 + int(0, 4) * 0.4, 81000, 0, -5, 90000])] as [string, number | null]));
  const order = one(MP_GRID_ORDERS);
  const after = rnd() < 0.3;
  const chances = Array.from({ length: 10 }, () => (rnd() < 0.05 ? 1 : rnd()));
  let at = 0;
  const unique = [...new Set(peers)];
  return { peers, laps: laps ?? null, order, after, chances, grid: buildRaceGrid(peers, { gridOrder: order, qualifyingTimes: laps ? new Map(laps) : undefined, fromQualifying: after, rng: () => chances[at++] }),
    times: sortQualifyingTimes(unique, new Map(laps ?? [])) };
});

const rulesSeen = VEHICLE_MODEL_IDS.map((v) => [v, vehicleClassOf(v), startTypeForClass(vehicleClassOf(v))]);
const allowed = (["any", "gt3", "f1", "road"] as const).flatMap((carClass) => [undefined, "lc26", "amg-gt3"].flatMap((vehicle) => [undefined, "lc26", "lc25", "amg-gt3", "liana"].map((c) => {
  const rule = { carClass, vehicle } as Parameters<typeof isVehicleAllowed>[1];
  return [carClass, vehicle ?? null, c ?? null, isVehicleRestricted(rule), isVehicleAllowed(c as never, rule), isVehicleAllowed(c as never, rule, { allowUnspecified: true })];
})));
const typed = ["07", "#7", " # 7", "##7", "1234", "", "७", "12 ", "a1", "\ufeff9"].map((v) => [v, cleanNumber(v) ?? null]);
const teams = ["Lotus", "  A   B ", "<b>", "x".repeat(40), "🏁".repeat(40), `${"x".repeat(31)} y`, "\n", "a\nb", "a\u2003b", "a\u007fb", "a\u0080b"].map((v) => [v, tidy(JSON.stringify(cleanTeam(v) ?? null))]);
const words = [...WORDS, ...[0x1f, 0x20, 0x21, 0x7e, 0x7f, 0x80, 0x9f, 0xa1, 0x200a, 0x200b, 0x200f, 0x2010, 0x2027, 0x2028, 0x202e, 0x202f, 0x2030, 0x2065, 0x2066, 0x2069, 0x206a].map((c) => `a${String.fromCharCode(c)}b`), "\u0085x", "a\u2066b", "\ufeffx y\u3000z", "\u007f"].map((v) => [v, tidy(JSON.stringify(cleanMessage(v)))]);

console.log(JSON.stringify({ messages, lobbySettings, grids, rulesSeen, allowed, typed, teams, words }));
