/**
 * What the web version's layouts after other projects' HUDs work out for themselves, for
 * `tests/third_party_test.cpp`: fingerprints of their functions over made-up cars and races. From the repository's
 * root:
 *
 *   npx tsx native/tools/third-party-reference.ts > native/tests/third_party_reference.inc
 */
import "./css-stub";
import { readFileSync } from "node:fs";
import path from "node:path";
import { transformSync } from "esbuild";

import * as data from "../../src/components/hud/third-party-data";
import { formatGap, formatLapTime, lapMark } from "../../src/components/hud/hud-format";
import * as tiny from "../../src/components/hud/styles/tinypedal-data";
import { printFingerprints, within } from "./fingerprint";

/* eslint-disable @typescript-eslint/no-explicit-any */
const chance = (share: number) => within(0, 1) < share;
const pick = (n: number) => Math.floor(within(0, n));
const maybe = <T>(share: number, value: () => T): T | null => (chance(share) ? null : value());
const textOf = (s: string): number[] => {
  const bytes = Buffer.from(s, "utf8");
  if (process.env.LINES) console.error(s);
  return [bytes.length, ...bytes];
};
const colour = (hex: string) => parseInt(hex.slice(1), 16);
const LENGTH = 1000;

/** Functions that a file keeps to itself: the text from one place to another, run by itself */
const own = (file: string, from: string, until: string, names: string[], given: Record<string, unknown> = {}): any => {
  const all = readFileSync(path.join(__dirname, "../../src/components/hud/styles", file), "utf8");
  const start = all.indexOf(from);
  const end = all.indexOf(until, start);
  if (start < 0 || end < 0) throw new Error(`${file}: ${from} not found`);
  const js = transformSync(all.slice(start, end), { loader: "ts", target: "es2022" }).code;
  return new Function(...Object.keys(given), `${js}; return { ${names.join(", ")} };`)(...Object.values(given));
};
const h2h = own("HeadToHeadHud.tsx", "function lapTime", "/** Gaining", ["lapTime", "gapText", "deltaText"]);
const { lapDelta } = own("HeadToHeadHud.tsx", "const lapDelta", "const CARD", ["lapDelta"]);
const { clock } = own("HeadToHeadHud.tsx", "function clock", "/** A fuel figure", ["clock"]);
const { spotterSides } = own("HeadToHeadHud.tsx", "const CAR_L", "const SpotterSide", ["spotterSides"]);

const cell = (c: { bg: string; fg: string }) => [colour(c.bg), colour(c.fg)];
const cells = () => {
  const low = within(60, 90);
  const temp = chance(0.02) ? NaN : within(-120, 220);
  return [
    ...cell(tiny.tinyPedalTyreColor(temp, [low, low + within(5, 30)])),
    ...cell(tiny.tinyPedalBrakeColor(chance(0.02) ? NaN : within(-120, 1000))),
    colour(tiny.tinyPedalDamageColor(within(0, 1), chance(0.05))),
    colour(tiny.tinyPedalPressureColor(chance(0.05) ? NaN : within(-1.5, 1.5))),
  ];
};
const ZONES = ["normal", "safe", "redline", "overrev"];
const revs = () => {
  const high = chance(0.03) ? 0 : within(4000, 12000);
  const low = chance(0.05) ? high + 50 : high * within(0.6, 0.95);
  const got = tiny.tinyPedalGearRpm(within(0, 1.1) * high, [low, high]);
  const bar = tiny.tinyPedalDeltaBar(chance(0.1) ? null : chance(0.05) ? 0 : within(-3, 3), chance(0.5) ? undefined : within(0, 3));
  return [got.frac, ZONES.indexOf(got.zone), Number(bar.has), Number(bar.gain), bar.leftPct, bar.widthPct];
};
const fuel = () => {
  const kg = chance(0.1) ? within(0, 1.6) : within(-0.5, 60);
  const perLap = maybe(0.2, () => (chance(0.1) ? 0.005 : within(0.5, 4)));
  const start = chance(0.1) ? 0 : within(0, 70);
  const best = maybe(0.4, () => within(50000, 120000));
  const last = maybe(0.4, () => within(50000, 120000));
  const race = chance(0.3) ? undefined : { totalLaps: chance(0.2) ? 0 : 1 + pick(30), lap: 1 + pick(30) };
  const t = { fuelKg: kg, bestLapTimeMs: best, lastLapTimeMs: last, race, trackProgress: within(-0.1, 1.1) } as any;
  const f = tiny.tinyPedalFuelSummary(t, perLap, start);
  const ratios = [0, 0, 0, 0].map(() => (chance(0.02) ? NaN : within(-0.8, 0.8)));
  const s = tiny.tinyPedalWheelTelemetry({ wheelSlipRatios: ratios, brake: within(0, 0.3), throttle: within(0, 0.3), speedKmh: within(0, 60) } as any);
  const loads = tiny.tinyPedalWheelLoadShare([0, 0, 0, 0].map(() => (chance(0.1) ? NaN : within(-200, 4000))) as any);
  return [
    f.remainingKg, f.lapsLeft ?? -1, f.minutesLeft ?? -1, f.endMarginKg ?? -999, f.refuelKg ?? -1, f.levelFrac, f.startFrac, Number(f.lowFuel),
    s.wheelLock, s.wheelSlip, ...loads,
  ];
};
const COMPOUNDS = ["soft", "medium", "hard", "intermediate", "wet"];
const FLAGS: Record<string, string> = {
  speeding: "Speeding", limiter: "Limit", doubleYellow: "Dbl yel", yellow: "Yellow", vsc: "VSC", blue: "Blue", pitBox: "In box", pitLane: "Pit", lowFuel: "Low fuel", finished: "Finish",
};
const PHASES = ["track", "approach", "lane", "box", "servicing", "released"];
const flags = () => {
  const speedKmh = within(0, 120);
  const pit = maybe(0.2, () => ({ phase: PHASES[pick(6)], overLimit: chance(0.3), limiterOn: chance(0.5), serviceLeftS: chance(0.3) ? 0 : within(0, 9) }));
  const race = maybe(0.2, () => {
    const yellow = pick(3);
    return { yellow: yellow > 0, doubleYellow: yellow === 2, vsc: chance(0.3) ? {} : undefined, blueFlag: chance(0.3) ? "C2" : null, standings: [{ isPlayer: true, finished: chance(0.2) }] };
  });
  const got = tiny.tinyPedalActiveFlags({ pit, race, speedKmh } as any, chance(0.3)).slice(0, 3);
  const tag = tiny.tinyPedalCompoundTag(COMPOUNDS[pick(5)] as any);
  return [
    got.length,
    ...got.flatMap((f) => [
      colour(f.bg),
      ...textOf(
        FLAGS[f.kind] + (f.kind === "limiter" ? ` ${Math.round(speedKmh)}` : f.kind === "pitBox" && pit!.serviceLeftS > 0 ? ` ${pit!.serviceLeftS.toFixed(1)}s` : ""),
      ),
    ]),
    ...textOf(tag.symbol),
    colour(tag.color),
  ];
};

const field = () => {
  const n = 1 + pick(14);
  const me = pick(n);
  return Array.from({ length: n }, (_, i) => ({
    driverCode: String(i),
    isPlayer: i === me,
    trackS: within(0, LENGTH),
    raceDistM: within(0, 4000),
    gapToLeaderS: within(0, 300),
    intervalS: chance(0.1) ? undefined : within(0, 120),
    inPit: chance(0.1),
    retired: chance(0.1),
    finished: chance(0.05),
    bestLapMs: maybe(0.2, () => 60000 + pick(4)),
    lastLapMs: maybe(0.2, () => 60000 + pick(4)),
  }));
};
const marks = (e: any, best: number | null) => [
  Number(Boolean(e.bestLapMs) && best !== null && e.bestLapMs <= best),
  Number(Boolean(e.lastLapMs) && best !== null && e.lastLapMs <= best),
  Number(Boolean(e.lastLapMs) && Boolean(e.bestLapMs) && e.lastLapMs <= e.bestLapMs),
];
const lists = () => {
  const standings = field();
  const best = maybe(0.3, () => 60000 + pick(4));
  const last = maybe(0.3, () => 60000 + pick(4));
  const t = { race: { standings }, bestLapTimeMs: best, lastLapTimeMs: last } as any;
  const fastest = data.sessionBestLapMs(t);
  const leader = chance(0.5);
  const rows = 4 + pick(8);
  const me = standings.find((e) => e.isPlayer)!;
  const order = data.leaderboardWindow(standings, rows).flatMap((e) => {
    const pos = standings.indexOf(e) + 1;
    const gap = leader ? (pos === 1 ? null : e.gapToLeaderS) : (e.intervalS ?? null);
    return [Number(e.driverCode), pos, gap ?? -1, e.isPlayer ? 0 : (e.raceDistM - me.raceDistM) / LENGTH, ...marks(e, fastest)];
  });
  const near = data.relativeCars(t, LENGTH, 1 + pick(4)).flatMap((c) => [Number(c.entry.driverCode), c.gapS, c.lapsAhead + 0, ...marks(c.entry, fastest)]);
  return [fastest ?? -1, ...order, -2, ...near];
};
/** RaceStack's sums, as it writes them out */
const neighbours = () => {
  const standings = field();
  const best = maybe(0.3, () => within(50000, 120000));
  const last = maybe(0.3, () => within(500, 120000));
  const i = standings.findIndex((e) => e.isPlayer);
  const me = standings[i];
  const lapS = data.referenceLapS({ bestLapTimeMs: best, lastLapTimeMs: last });
  const myLast = last ?? me.lastLapMs;
  const out: number[] = [i + 1, ...textOf(h2h.lapTime(best ?? me.bestLapMs)), ...textOf(h2h.lapTime(myLast))];
  for (const [at, other] of [[i - 1, standings[i - 1]], [i + 1, standings[i + 1]]] as const) {
    const split = maybe(0.5, () => ({ driverCode: chance(0.8) ? String(at) : "x", gapS: within(0, 90) }));
    if (!other) {
      out.push(-1);
      continue;
    }
    const gap = split?.driverCode === other.driverCode ? split.gapS : me.gapToLeaderS - other.gapToLeaderS;
    const delta = lapDelta(myLast, other.lastLapMs);
    out.push(at, ...textOf(h2h.lapTime(other.bestLapMs)), ...textOf(h2h.lapTime(other.lastLapMs)), ...textOf(h2h.gapText(gap, lapS, "N/A")), ...textOf(h2h.deltaText(delta, "N/A")));
  }
  return out;
};
const texts = () => [
  ...textOf(h2h.lapTime(maybe(0.1, () => within(-1000, 7000000)))),
  ...textOf(h2h.deltaText(maybe(0.1, () => (chance(0.1) ? 0 : within(-90, 90))), "N/A")),
  ...textOf(clock(within(-10, 20000))),
];
const sides = () => {
  const radar = Array.from({ length: pick(6) }, () => ({ x: within(-5, 5), z: within(-6, 6), yaw: 0 }));
  const got = spotterSides({ radar } as any);
  return [...(got.left ?? [-1]), ...(got.right ?? [-1])];
};

const COLOURS = { HUD_BEST: 0, HUD_GAIN: 1, HUD_LOSS: 2, HUD_CAUTION: 3 };
const { sectorFill } = own("BlocksHud.tsx", "function sectorFill", "// ---- Leaderboard", ["sectorFill"], { lapMark, ...COLOURS });
const grandPrix = own("GrandPrixHud.tsx", "function tyreTempColor", "function sessionLabel", ["tyreTempColor", "tyreWearColor"]);
const { compoundMeta } = own("GrandPrixHud.tsx", "function compoundMeta", "/**", ["compoundMeta"]);
const { compactStandings } = own("GrandPrixHud.tsx", "function compactStandings", "/**", ["compactStandings"]);
const blocks = () => {
  const ms = 60000 + pick(5) / 2;
  const deltaS = chance(0.1) ? null : chance(0.05) ? NaN : within(-13, 13);
  const { k } = own("BlocksHud.tsx", "const k = has", "const w = ", ["k"], { has: deltaS !== null && Number.isFinite(deltaS), deltaS, DELTA_BAR_S: 10 });
  return [sectorFill(ms, maybe(0.2, () => 60000 + pick(5) / 2), maybe(0.3, () => 60000 + pick(5) / 2), chance(0.5)), k];
};
const PIT = (e: any) => (e.inPit && !e.retired && !e.finished ? "PIT" : null);
const gapWords = () => {
  const standings = field().map((e) => ({ ...e, lap: 1 + pick(5) })) as any[];
  const gaps = chance(0.5) ? "leader" : "interval";
  const w = { out: "Out", finished: "Finished", leader: "Leader", lapsDown: (n: number) => `+${n} Lap${n === 1 ? "" : "s"}` };
  const { gapText } = own("BlocksHud.tsx", "const gapText", "return (\n    <section", ["gapText"], { w, pitGap: PIT, leaderLap: standings[0].lap, gaps });
  const me = compactStandings(standings).flatMap(({ i }: any) => [i]);
  // In Grand Prix's: a car that is out says so before anything else
  const i = pick(standings.length);
  const e = standings[i];
  const { gap } = e.retired
    ? { gap: "OUT" }
    : own("GrandPrixHud.tsx", "const gap =\n                    pitGap(e)", "const cMeta", ["gap"], { pitGap: PIT, e, i, standings, towerGaps: gaps, formatGap, formatLapTime });
  return [...standings.flatMap((e, i) => textOf(gapText(e, i + 1))), me.length, ...me, ...textOf(gap)];
};
const tyres = () => {
  const meta = compoundMeta(COMPOUNDS[pick(5)]);
  return [colour(grandPrix.tyreTempColor(Math.round(within(55, 120)))), colour(grandPrix.tyreWearColor(Math.round(within(25, 75)))), ...textOf(meta.letter), colour(meta.color)];
};
const flagRow = () => {
  const final = chance(0.4);
  const race = maybe(0.15, () => {
    const vsc = chance(0.15) ? { phase: chance(0.5) ? "ending" : "deployed", deltaS: within(-1.5, 1.5) } : undefined;
    const yellow = chance(0.6) ? 0 : 1 + pick(2);
    return {
      phase: chance(0.15) ? "finished" : "racing", vsc, yellow: yellow > 0, doubleYellow: yellow === 2, blueFlag: chance(0.3) ? "ABC" : null, blueFlagWarn: chance(0.5),
      disqualified: chance(0.2), retired: chance(0.2),
    };
  });
  const weighted = chance(0.5);
  const tl = {
    pending: chance(0.1) ? { stage: "give_back" } : null, message: chance(0.15) ? { kind: "lap_invalid" } : null, strikesPerPenalty: chance(0.3) ? 0 : 3,
    ladder: { scoring: weighted ? "weighted_pts" : "strikes" }, warnings: weighted ? pick(12) / 4 : pick(3),
  };
  const t = { offTrack: chance(0.3), currentLapTimeMs: within(0, 12000) };
  const lapInvalid = chance(0.3);
  if (tl.pending) return [-1];
  const w = {
    raceFinished: "Race finished", vsc: (m: any) => `VSC · ${m.delta}s`, vscEnding: (m: any) => `VSC ending · ${m.delta}s`, doubleYellow: "Double yellow", yellowFlag: "Yellow flag",
    offTrackStrikes: (a: string, b: number) => `Off track · ${a}/${b}`, offTrack: "Off track", lapDeleted: "Lap deleted", lastLap: "Last lap",
    blueFlag: (warn: boolean, driver: string) => (warn ? `Blue flag · Yield now to ${driver}` : `Blue flag · Let ${driver} through`),
  };
  const out = race?.disqualified ? "Disqualified" : race?.retired ? "Retired" : null;
  const { row } = own("BlocksHud.tsx", "const row =\n    race?.phase", "if (!row)", ["row"], { race, tl, t, w, out, lapInvalid, onFinalLap: () => race !== null && final });
  if (!row) return [-1];
  const fill = ["player", "flag-black", "flag-yellow", "flag-blue", "flag-white"].findIndex((name) => row.cls.includes(`bg-(--blk-${name})`));
  return [fill, ...textOf(row.text)];
};

printFingerprints("third-party-reference.ts", 400, { cells, revs, fuel, flags, lists, neighbours, texts, sides, blocks, gapWords, tyres, flagRow });
