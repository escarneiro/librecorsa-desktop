/**
 * Cars' state packets as the web version writes, bundles, reads and checks them: made-up ones, and the same with bytes
 * changed, cut and added; and the drivers' three letters. For `tests/car_packet_test.cpp`. From the repository's root:
 *
 *   npx tsx native/tools/car-packet-reference.ts > native/tests/car_packet_reference.json
 *
 * With WIDE=1 many more, too many to keep: read by the test with LCD_CAR_PACKET_REFERENCE=FILE
 */
import {
  decodeState, encodeBundles, encodeState, fromHalf, isBundle, packQuat, PROTOCOL_VERSION, stateInfoJson, StateInfoMemory, statePacketsOf,
  toHalf, unpackQuat,
} from "../../src/lib/net/state-codec";
import { dedupeDriverCodes, normalizeDriverCode, sanitizePacket, type NetworkVehiclePacket } from "../../src/lib/net/wire";
import { TIRE_COMPOUNDS, VEHICLE_MODEL_IDS } from "../../src/types/f1";

const wide = Boolean(process.env.WIDE);
let state = 0x1234567;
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
const hex = (b: ArrayBuffer | Uint8Array) => Buffer.from(b instanceof Uint8Array ? b : new Uint8Array(b)).toString("hex");
/** A double as its bits, so that nothing is lost on the way */
const bits = (x: number) => {
  const v = new DataView(new ArrayBuffer(8));
  v.setFloat64(0, Number.isNaN(x) ? NaN : x);
  return v.getBigUint64(0).toString(16);
};

const NAMES = [
  "Éric", "Apex Falcon 27", "José  María", "ß", "ﬁnn", "Łukasz Żak", "Ångström", "İpek", "ıi", "Дмитрий", "山田 太郎", "K", "ſam", "Đorđe", "a", "42", "7up", "X Æ A-12",
  "o'Neill", "Jean-Luc Picard", "🏎️ Racer", "👩‍🚀👩‍🚀👩‍🚀👩‍🚀👩‍🚀👩‍🚀", "<b>bold</b>", "tab\there", "", " ", "...", "Van der Berg", "ŉdou", "Ǆamal", "e\u0301\u0301ric", "\ud83c<>\udfce x",
  "0123456789abcdefgh", "\ud800half", "Driver", "peer", "Zoë 3", "ΑΒΓ abc", "ａｂｃ", "①②③", "a1b2", "123a", "Bob", "Al B", "Ann Lee", "Bo Li", "Ann Bo", "1a2", "12a4", "Jo 1a", "x\u007fy\u0080z", "a\u02ffb c", "\u0301bc", "A Lo", "1234A Bob",
];
const CODES = ["HAM", "ver", "é1", "", "  ", "12", "1234A", "DR2", "🏁", "ÀB", "a", "ß", "...x", "99z", "LONGER", "ap", "fa", "1"];
const IDS = ["peer_ab12", "PEER-9x", "bot_1", "peer12a", "peer_123a", "peer1", "peer_xyz", "host", "a", "12", "guest-0a7f", "Peer", "x_y-z", "peerpeer1"];
const TRACKS = ["test_pad", "rwanda_official_short", "mod:kunos.imola/imola", "x".repeat(70), "<script>", "", "pista-é", "🏎️".repeat(30)];
const colour = () => (rnd() < 0.8 ? `#${int(0, 0xffffff).toString(16).padStart(6, "0")}` : one(["red", "#12345", "#1234567", "#GGGGGG", "", "#ABCDEF"]));

const ONCE = [NaN, Infinity, -Infinity, 1e300, -1e300, 0, -0];
const v = (lo: number, hi: number) => (rnd() < 0.004 ? one(ONCE) : from(lo, hi));

function made(): NetworkVehiclePacket {
  const q = [from(-1, 1), from(-1, 1), from(-1, 1), from(-1, 1)];
  const l = Math.hypot(...q);
  const wildTurn = rnd() < 0.03;
  return {
    peerId: rnd() < 0.96 ? one(IDS) : one(["", "with space", "x".repeat(65), "é", "x".repeat(64), "semi;colon"]),
    driverCode: one(CODES),
    teamColorHex: colour(),
    liveryId: maybe(0.7, () => one([null, "white", "custom", "mod:thing", "", "l".repeat(40), "🎨".repeat(20)])),
    customLivery: maybe(0.3, () => ({ primary: colour(), secondary: colour(), accent: colour() })),
    vehicle: maybe(0.85, () => one([...VEHICLE_MODEL_IDS, "vf26", "tractor", "toString"] as never[])),
    trackId: maybe(0.8, () => one(TRACKS)),
    timestampMs: rnd() < 0.97 ? from(0, 1e9) : one([NaN, 1e16, -1e15, 1.5]),
    pos: [v(-3000, 3000), v(-50, 500), v(-3000, 3000)],
    quat: (wildTurn ? one([[0, 0, 0, 0], [NaN, 0, 0, 1], [0, 0, 0, -5], [1e-9, 0, 0, 0]]) : q.map((c) => c / l)) as NetworkVehiclePacket["quat"],
    linVel: [v(-90, 90), v(-9, 9), v(-200, 200)],
    angVel: [v(-3, 3), v(-3, 3), v(-40, 40)],
    steerAngle: v(-1.2, 1.2),
    wheelRPMs: [v(0, 2500), v(0, 2500), v(-50, 12000), v(0, 70000)],
    throttle: v(-0.1, 1.1),
    brake: v(-0.1, 1.1),
    trackS: v(-100, 25000),
    speedKmh: v(-10, 700),
    seq: maybe(0.95, () => int(0, 4294967295)),
    sendDelayMs: maybe(0.8, () => v(-1, rnd() < 0.05 ? 7000 : 20)),
    name: maybe(0.85, () => one(NAMES)),
    race: maybe(0.6, () => ({
      id: one(["r1", "race-ü", "i".repeat(40), ""]),
      dist: v(-200, 90000),
      fin: rnd() < 0.7 ? null : v(0, 5000),
      laps: maybe(0.4, () => one([0, 3, 99, 100, 1.5, -1])),
      best: rnd() < 0.4 ? null : v(60000, 200000),
      last: maybe(0.7, () => (rnd() < 0.3 ? null : v(60000, 200000))),
      pen: maybe(0.3, () => one([0, 5, 10.5, 601])),
      cmp: maybe(0.7, () => one([...TIRE_COMPOUNDS, "hyper"] as never[])),
      tu: maybe(0.2, () => one([0, 12, 99, 100, 2.5])),
      ret: maybe(0.1, () => one([1, 0] as 1[])),
    })),
    hz: maybe(0.1, () => true),
    fl: maybe(0.1, () => true),
    pit: maybe(0.1, () => true),
    off: maybe(0.1, () => true),
  };
}

/** Half a surrogate pair is U+FFFD in the port's UTF-8 */
const text = (s: string | null | undefined) => s === null ? null : s?.replace(/[\ud800-\udbff](?![\udc00-\udfff])|(?<![\ud800-\udbff])[\udc00-\udfff]/g, "\ufffd");
/** What the check made of a packet, as the test writes ours */
function said(p: NetworkVehiclePacket) {
  const r = p.race;
  return {
    peer: p.peerId, n: p.seq,
    v: [p.timestampMs, p.sendDelayMs ?? -1, ...p.pos, ...p.quat, ...p.linVel, ...p.angVel, p.steerAngle, p.throttle, p.brake, ...p.wheelRPMs, p.trackS, p.speedKmh].map(bits).join(),
    f: [p.hz, p.fl, p.pit, p.off].map((x) => (x ? 1 : 0)).join(""),
    code: p.driverCode, col: p.teamColorHex, liv: "liveryId" in p ? text(p.liveryId) : undefined,
    own: p.customLivery ? [p.customLivery.primary, p.customLivery.secondary, p.customLivery.accent].join() : undefined,
    name: text(p.name), car: p.vehicle, trk: text(p.trackId),
    race: r ? [text(r.id), ...[r.dist, r.fin, r.laps, r.best, r.last, r.pen].map((x) => (x === null || x === undefined ? "-" : bits(x))), r.cmp ?? "-", r.tu ?? "-", r.ret ?? 0].join("|") : undefined,
  };
}

// What is sent: a checked packet each time, as the game's own are
const clean: NetworkVehiclePacket[] = [];
const messages: Uint8Array[] = [];
const written: unknown[] = [];
for (let i = 0; i < (wide ? 20000 : 250); i++) {
  const raw = made();
  const info = rnd() < 0.7;
  const rawBytes = new Uint8Array(encodeState(raw, info ? stateInfoJson(raw) : undefined));
  messages.push(rawBytes);
  const checked = sanitizePacket(raw);
  if (!checked) continue;
  clean.push(checked);
  const bytes = encodeState(checked, info ? stateInfoJson(checked) : undefined);
  if (written.length < 150) written.push({ in: said(checked), info, out: hex(bytes) });
}

// Bytes nobody would send
const hostile = (b: Uint8Array): Uint8Array => {
  const out = Uint8Array.from(b);
  switch (int(0, 6)) {
    case 0: return out.subarray(0, int(0, out.length));
    case 1: return Uint8Array.from([...out, ...Array.from({ length: int(1, 1100) }, () => int(0, 255))]);
    case 2: out[int(0, Math.min(62, out.length - 1))] = int(0, 255); return out;
    case 3: for (let i = 0; i < 4; i++) out[int(0, out.length - 1)] = int(0, 255); return out;
    case 4: out[1] = int(0, 7); return out;
    case 5: out[62] = int(0, 255); return out;
    default: out[0] = int(0, 9); return out;
  }
};
/** The same packet with another tail */
const withTail = (b: Uint8Array, json: Uint8Array): Uint8Array => {
  const id = b[62];
  const head = b.slice(0, 63 + id);
  head[1] = 4;
  return Uint8Array.from([...head, json.length & 255, json.length >> 8, ...json]);
};
const TAILS: (string | number[])[] = [
  "", "null", "[]", "3", "{}", "{", '{"name":1,"driverCode":null,"race":[]}', '{"name":"a","name":"b"}', '{"race":{"id":"r"}}', '{"race":{"id":7}}', '{"name":"\\ud800","trackId":"\\ud83d\\ude00"}',
  '{"driverCode":"\\u0041bc"} ', ' {"liveryId":null}', '{"liveryId":3,"customLivery":[1]}', '{"customLivery":{"primary":"#123456","secondary":"#abcdef"}}', '{"customLivery":{"primary":"#123456","secondary":"#abcdef","accent":7}}',
  '{"race":{"id":"r","fin":1e999,"best":-0,"last":1e7,"pen":600,"laps":2.0,"tu":1e1,"ret":1.0}}', '{"name":"x",}', "{'name':'x'}", '{"__proto__":{"name":"y"}}', '{"name":"a\u0001b"}', '{"name":"a\\u0001b"}',
  [0xef, 0xbb, 0xbf, 0x7b, 0x7d], [0x7b, 0x22, 0x6e, 0x61, 0x6d, 0x65, 0x22, 0x3a, 0x22, 0xff, 0xc3, 0x28, 0xe2, 0x82, 0x22, 0x7d], "[".repeat(400), '{"vehicle":"constructor"}', '{"vehicle":"vf26","teamColorHex":"#abcdef\\n"}',
];
const received = messages.flatMap((m) => (rnd() < 0.5 ? [m] : [m, hostile(m)]));
for (const t of TAILS) received.push(withTail(messages[int(0, 5)], typeof t === "string" ? new TextEncoder().encode(t) : Uint8Array.from(t)));

// Who it is, but in a race of no distance; then the same car again, with one
{
  const p = { ...clean.find((c) => c.race)!, peerId: "later" };
  received.push(new Uint8Array(encodeState({ ...p, race: undefined }, stateInfoJson(p))), new Uint8Array(encodeState(p)));
}

// Each value at its limit and just past it, there and as it is written
const edges: NetworkVehiclePacket[] = [];
{
  const p: NetworkVehiclePacket = {
    peerId: "edge", driverCode: "EDG", teamColorHex: "#000000", timestampMs: 1, pos: [0, 0, 0], quat: [0, 0, 0, 1], linVel: [0, 0, 0], angVel: [0, 0, 0],
    steerAngle: 0, wheelRPMs: [0, 0, 0, 0], throttle: 0, brake: 0, trackS: 0, speedKmh: 0, seq: 1, name: "Edge",
    race: { id: "r", dist: 0, fin: null, best: null, last: null },
  };
  const near = (x: number) => [x, x * 1.02, x * 0.98];
  for (const x of [...near(1e5), ...near(-1e5), ...near(2e5)]) edges.push({ ...p, pos: [x, 0, 0] }, { ...p, pos: [0, 0, x] });
  for (const x of [...near(1e15), ...near(-1e15)]) edges.push({ ...p, timestampMs: x });
  for (const x of [...near(-1e4), ...near(1e7)]) edges.push({ ...p, trackS: x }, { ...p, race: { ...p.race!, dist: x } });
  for (const x of [NaN, Infinity]) edges.push({ ...p, trackS: x, steerAngle: x, throttle: x, brake: x, speedKmh: x, sendDelayMs: x });
  for (const x of [1000, 1000.1, 1010, 6553.5, 6600, 1e9, -1]) edges.push({ ...p, sendDelayMs: x });
  for (const x of [600, 600.01, 655.35, 660, 1e6]) edges.push({ ...p, speedKmh: x });
  for (const x of [1, -1, 1.05, -1.05, 5, -5, 1.0001]) edges.push({ ...p, steerAngle: x, throttle: x, brake: x });
  for (const id of ["x".repeat(64), "x".repeat(65), "x".repeat(63), " ", "~", "a~", "a ", "\u007f"]) edges.push({ ...p, peerId: id });
  for (const q of [[0, 0, 0, -0.5], [0, 0, 0, 0.25], [-0, 0, 0, 0], [0.7071067811865476, 0.7071067811865476, 0, 0], [0.7072, 0.707, 0.0001, 0], [0.5774, 0.5774, 0.5774, 0]]) edges.push({ ...p, quat: q as [number, number, number, number] });
  for (const name of ["a\u001fb", "a\u0020b", "a\u007fb", "a\u0080b", "\ud83c\udfce".repeat(17), "\udfce\ud83c", "a\ud83c", "\ud7ff\udc00", "\ud83c\ue000"]) edges.push({ ...p, name });
  for (const c of ["#0000000", "#00000", "x000000", "#00000g", "#00000G", "#ffffff", "#FFFFFF", "#g00000"]) edges.push({ ...p, teamColorHex: c });
}
const edgeBytes = edges.map((p) => new Uint8Array(encodeState(p, stateInfoJson(p))));
received.push(...edgeBytes);
{
  // Steering a byte below what is ever written, a turn whose three small parts are all at their most, every length
  const b = Uint8Array.from(edgeBytes[0]);
  b[44] = 0x80;
  const c = Uint8Array.from(edgeBytes[0]);
  c.set([0xff, 0xff, 0xff, 0x3f], 28);
  received.push(b, c);
  for (let i = 0; i <= edgeBytes[2].length; i++) received.push(edgeBytes[2].slice(0, i));
}

const memory = new StateInfoMemory();
const read = received.map((bytes) => {
  const d = decodeState(bytes, memory);
  if (!d.ok) return { b: hex(bytes), r: d.reason };
  const p = sanitizePacket(d.packet);
  if (!p) return { b: hex(bytes), r: "unusable" };
  if (d.info) memory.set(p.peerId, d.info);
  return { b: hex(bytes), info: d.info ? 1 : 0, p: said(p) };
});

// Several in one message
const bundles = Array.from({ length: wide ? 300 : 12 }, (_, k) => {
  const some = Array.from({ length: k === 0 ? 0 : k === 1 ? 90 : k === 3 ? 70 : k === 4 ? 64 : k === 2 ? 40 : int(1, 24) }, () => (k === 2 ? new Uint8Array(1024) : k === 3 || k === 4 ? new Uint8Array(k === 3 ? 63 : 190) : one(messages)));
  const out = encodeBundles(some);
  return { in: some.map((b) => (messages.includes(b) ? messages.indexOf(b) : -b.length)), out: k < 5 ? out.map((b) => b.byteLength) : out.map(hex) };
});
const opened = Array.from({ length: wide ? 5000 : 60 }, (_, i) => {
  const [bundle] = encodeBundles(Array.from({ length: int(1, 3) }, () => one(clean)).map((p) => encodeState(p)));
  let b = new Uint8Array(bundle);
  switch (i % 6) {
    case 1: b = b.slice(0, int(0, b.length)); break;
    case 2: b[2] = int(0, 80); break;
    case 3: b[int(1, 5)] = int(0, 255); break;
    case 4: b = Uint8Array.from([...b, 0]); break;
    case 5: b = b.slice(b[2] ? 5 : 0); break;
  }
  return { b: hex(b), is: isBundle(b), n: statePacketsOf(b).map((p) => p.length) };
});

const halves = Array.from({ length: wide ? 100000 : 400 }, (_, i) => {
  const x = i < 18 ? [6.103515625e-5, 6.09755516e-5, 2.98023223876953125e-8, 2.9802326e-8, 1.4901161e-8, 3.05175781e-5, 0, -0, NaN, Infinity, -Infinity, 65504, 65519.99, 65520, 5.9e-8, 2.9e-8, 6.1e-5, 1e300][i] : from(-1, 1) * 10 ** from(-9, 6);
  return [bits(x), toHalf(x)];
});
let h = 0x811c9dc5;
for (let i = 0; i < 65536; i++) for (const c of bits(fromHalf(i))) h = Math.imul(h ^ c.charCodeAt(0), 0x01000193);
const turns = Array.from({ length: wide ? 50000 : 150 }, (_, i) => {
  const q = i < 5 ? [[0, 0, 0, 0], [0, 0, 0, 1], [0.5, 0.5, 0.5, 0.5], [-0.5, 0.5, -0.5, 0.5], [NaN, 1, 0, 0]][i] : [from(-1, 1), from(-1, 1), from(-1, 1), from(-1, 1)];
  const packed = packQuat(q);
  return [q.map(bits).join(), packed, unpackQuat(packed).map(bits).join()];
});

const letters = (wide ? Array.from({ length: 40000 }, () => [one([...CODES, undefined]), one([...NAMES, undefined, String.fromCodePoint(int(0x80, 0x2fff)) + String.fromCodePoint(int(0x80, 0x24ff)) + "b"]), one(IDS)] as const)
  : [...NAMES.flatMap((n) => [[undefined, n, one(IDS)], [one(CODES), n, one(IDS)]] as const), ...CODES.map((c) => [c, undefined, one(IDS)] as const), ...IDS.map((i) => [undefined, undefined, i] as const)])
  .map(([c, n, id]) => [text(c) ?? null, text(n) ?? null, id, normalizeDriverCode(c, n, id)]);
const lists = Array.from({ length: wide ? 2000 : 25 }, (_, k) => {
  const list = Array.from({ length: k === 0 ? 140 : int(1, 24) }, (_, i) => ({
    id: rnd() < 0.03 ? "id0" : `id${i}`,
    code: k === 0 ? "XYZ" : maybe(0.7, () => one(CODES)),
    name: k === 0 ? undefined : maybe(0.8, () => one([...NAMES.slice(0, 20), "Alan Prost", "Alain Prost", "Alex Prosser"])),
  }));
  return [list.map((e) => [e.id, text(e.code) ?? null, text(e.name) ?? null]), [...dedupeDriverCodes(list)]];
});

console.log(JSON.stringify({ protocol: PROTOCOL_VERSION, written, read, messages: messages.map(hex), bundles, edges: edges.map((p, i) => ({ in: said(p), out: hex(edgeBytes[i]) })).filter((e) => !/\ufffd/.test(JSON.stringify(e.in))), opened, halves, halfHash: h >>> 0, turns, letters, lists }));
