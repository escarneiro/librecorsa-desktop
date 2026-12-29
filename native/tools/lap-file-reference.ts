/**
 * Laps from files as the web version reads them (`validateLapRecording`): good ones, damaged ones and old ones; with the
 * keys of the test circuits' shapes and which ids are mod cars', for `tests/lap_recording_test.cpp`. From the
 * repository's root:
 *
 *   npx tsx native/tools/lap-file-reference.ts > native/tests/lap_file_reference.json
 */
import { readFileSync } from "node:fs";
import { getActiveTrackData, setActiveTrack } from "../../src/lib/track-data";
import { trackGeometryKey } from "../../src/lib/sim/ghost-align";
import { validateLapRecording } from "../../src/lib/sim/lap-recorder";
import { exportLapFile } from "../../src/lib/sim/ghost-store";
import { isLapModCarId } from "../../src/lib/sim/lap-types";

const row = (t: number, s: number, x = s) => [t, s, x, 0, 0, 0, 0, 0, 1, 100, 1, 0, 0, 3];
const conditions = { assists: "pro", compound: "soft", surface: "dry", realism: "full", physicsVersion: 9 };
const base = {
  version: 1, trackId: "made_up", vehicle: "vw-scirocco-gtx", driverName: "Driver", driverCode: "DRV", lapTimeMs: 30000,
  sectorTimesMs: [9000, 9000, 12000], recordedAt: 1700000000000, sampleHz: 20, data: [...row(0, 0), ...row(15, 500), ...row(30, 1000)],
};
const laps: { name: string; input: string; out: string }[] = [];
const text = (name: string, input: string) => {
  let raw: unknown = null;
  try {
    raw = JSON.parse(input);
  } catch {}
  laps.push({ name, input, out: JSON.stringify(validateLapRecording(raw)) });
};
const lap = (name: string, over: object) => text(name, JSON.stringify({ ...base, ...over }));
const without = (key: string) => text(`without ${key}`, JSON.stringify({ ...base, [key]: undefined }));

lap("plain", {});
for (const key of Object.keys(base)) without(key);
text("cut short", JSON.stringify(base).slice(0, 200));
for (const s of ["", "[]", "null", "7", '"lap"', "{}"]) text(`only ${s}`, s);
text("too big a number", JSON.stringify(base).replace("30000", "1e999"));
for (const version of [0, 2, "1", null]) lap(`version ${version}`, { version });
for (const trackId of ["", 5, "x".repeat(64), "x".repeat(65), "é".repeat(64), "mod:a.b/c"]) lap(`circuit ${trackId}`, { trackId });
for (const vehicle of ["vf26", "lc26", "nissan-r33-jgtc", "none", "toString", 3]) lap(`car ${vehicle}`, { vehicle });
for (const driverName of ["", "  A <b>\u0007name that is much too long ", "ünï\u00a0", "\ud83d\ude00".repeat(9), 4]) lap(`name ${driverName}`, { driverName });
for (const driverCode of ["abc", "AB", "ABCD", "A1C", "ß", "ﬃ", "", 1]) lap(`code ${driverCode}`, { driverCode });
for (const lapTimeMs of [19999.9, 900000.1, "30000", 28500, 28499, 31500, 31501]) lap(`time ${lapTimeMs}`, { lapTimeMs });
for (const recordedAt of [-5, 0.5, "x"]) lap(`recorded ${recordedAt}`, { recordedAt });
for (const sampleHz of [0.9, 1, 120, 121]) lap(`rate ${sampleHz}`, { sampleHz });
for (const sectorTimesMs of [[1, 2], [1, 2, 0], [1, 2, 3, 4], [1, 2, null], "1", [1.5, 2.25, 3]]) lap(`sectors ${sectorTimesMs}`, { sectorTimesMs });
lap("shortest", { lapTimeMs: 20000, data: [...row(0, 0), ...row(20, 1000)] });
lap("longest", { lapTimeMs: 900000, data: [...row(0, 0), ...row(900, 1000)] });
lap("a bit over the longest", { lapTimeMs: 900001, data: [...row(0, 0), ...row(900, 1000)] });
lap("a sector of nearly nothing", { sectorTimesMs: [1, 2, 0.05] });
// 1200 m back at 430 and at 415 km/h, and in just long enough to be judged
for (const seconds of [10.05, 10.41, 0.021]) lap(`back in ${seconds} s`, { data: [...row(0, 1190), ...row(1, 1200), ...row(1 + seconds, 0), ...row(15, 500), ...row(30, 1000)] });
lap("one sample", { data: row(30, 0) });
lap("no sample", { data: [] });
lap("a number short", { data: base.data.slice(1) });
lap("text in the data", { data: [...base.data.slice(0, -1), "3"] });
lap("back in time", { data: [...row(0, 0), ...row(16, 400), ...row(15, 500), ...row(30, 1000)] });
lap("twice the same time", { data: [...row(0, 0), ...row(15, 400), ...row(15, 500), ...row(30, 1000)] });
lap("an out-lap first", { data: [...row(0, 4000), ...row(1, 4050), ...row(2, 0), ...row(15, 500), ...row(30, 1000)] });
lap("a jump too short to be one", { data: [...row(0, 900), ...row(1, 950), ...row(2, 0), ...row(15, 500), ...row(30, 1000)] });
lap("a slow way back", { data: [...row(0, 4000), ...row(1, 4050), ...row(12, 0, 4060), ...row(15, 500, 4100), ...row(30, 1000)] });
lap("a jump in no time", { data: [...row(0, 4000), ...row(1, 4050), ...row(1.01, 0), ...row(15, 500), ...row(30, 1000)] });
lap("a jump past the middle", { data: [...row(0, 0), ...row(1, 3000), ...row(28, 4000), ...row(29, 0), ...row(30, 1000)] });
lap("too many samples", { data: Array.from({ length: 20001 }, (_, i) => row(i * 0.0015, i * 0.05)).flat() });
for (const [key, values] of Object.entries({
  assists: ["semi_pro", "assisted", "none", 1], compound: ["supersoft", "wet", "c5"], surface: ["wet", "damp"], realism: ["casual", "standard", "simulation"],
  physicsVersion: [1, 0, 999999, 1000000, 1.5, "9"], input: ["keyboard", "touch", "mind", 2], fixedSetup: [true, false, 1], damage: [true, false, "yes"],
})) for (const value of values) lap(`${key} ${value}`, { conditions: { ...conditions, [key]: value } });
for (const bad of [null, 5, "pro", []]) lap(`conditions ${JSON.stringify(bad)}`, { conditions: bad });
for (const modCar of ["mod:a.b/c", "mod:?", "mod:A.b/c", 5]) lap(`mod car ${modCar}`, { modCar });
for (const mod of [true, false, 1]) lap(`mod ${mod}`, { mod });
for (const wallHit of [true, false, 1]) lap(`wall ${wallHit}`, { wallHit });
for (const trackGeometry of ["0123abcd", "0123ABCD", "0123abc", "0123abcde", "0123abcg", 5]) lap(`shape ${trackGeometry}`, { trackGeometry });
for (const trackLengthM of [100, 100.1, 99999.9, 100000, "500"]) lap(`length ${trackLengthM}`, { trackLengthM });
const setup = { v: 1, vehicle: "vw-scirocco-gtx", name: "Mine", chassis: { frontWingDeg: 3 }, compound: "soft" };
lap("a setup", { setup });
lap("another car's setup", { setup: { ...setup, vehicle: "nissan-r33-jgtc" } });
lap("a setup that isn't one", { setup: { v: 9 } });
lap("everything", { conditions: { ...conditions, input: "wheel", fixedSetup: true, damage: true }, mod: true, modCar: "mod:a.b/c", wallHit: true, trackGeometry: "0123abcd", trackLengthM: 1000.5, setup, extra: 1 });

const shapes = [
  ["test_pad", "test-content/tracks/test_pad/track_data.json"],
  ["hilly", "native/tests/hilly_track.json"],
].map(([id, track]) => {
  setActiveTrack(id, JSON.parse(readFileSync(track, "utf8")));
  return { id, track, key: trackGeometryKey(getActiveTrackData()) };
});
const a = (n: number) => "a".repeat(n);
const modCars = ["mod:a.b/c", "mod:a.b/c ", "mod:a.b", "mod:.b/c", "mod:a./c", "mod:a.b/", "a.b/c", "mod:-a.b/c", "mod:a-_1.0b/9", `mod:${a(16)}.${a(24)}/${a(16)}`, `mod:${a(17)}.b/c`, `mod:a.${a(25)}/c`, `mod:a.b/${a(17)}`, "mod:a.b/c/d", "mod:?", ""].map((id) => ({ id, is: isLapModCarId(id) }));
// What a lap's file is called when it is saved
const saved = { download: "", href: "", click() {}, remove() {} };
(globalThis as Record<string, unknown>).document = { createElement: () => saved, body: { appendChild() {} } };
const files = [
  ["test_pad", "vw-scirocco-gtx", 83456], ["mod:a.b/c", "lc26", 59999.6], ["mod:a.b--c/d_1", "é x", 60000], ["é", "::", 599999.4], ["a", "b", 61001], ["", "-", 3723004],
].map(([trackId, vehicle, lapTimeMs]) => {
  exportLapFile({ ...base, trackId, vehicle, lapTimeMs } as never);
  return { trackId, vehicle, lapTimeMs, name: saved.download };
});
console.log(JSON.stringify({ laps, shapes, modCars, files }, null, 1));
