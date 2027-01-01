/**
 * What the web's in-car menu shows on its Info tab in practice, for tests/mfd_sheets_test.cpp (hud/mfd_sheets): the
 * laps it keeps of made-up drives (`useLapHistory`, run frame by frame), the lap list and the tyres rendered to HTML as
 * in the browser with their texts read back out, and the closed menu's line. From the repository's root:
 *
 *   npx tsx native/tools/mfd-sheets-reference.ts > native/tests/mfd_sheets_reference.json
 */
import "./css-stub";
import React from "react";
import { renderToStaticMarkup } from "react-dom/server";
import { EnergySheet, StandingsSheet, TyresSheet } from "../../src/components/hud/mfd/InfoSheets";
import { mfdLook } from "../../src/components/hud/mfd/look";
import { useMfdText } from "../../src/components/hud/mfd/text";
import { fuelStrategy, useLapHistory, type LapRecord } from "../../src/components/hud/mfd-data";
import { MultiPageMfd } from "../../src/components/hud/MultiPageMfd";
import { I18nProvider } from "../../src/i18n/I18nProvider";

// mulberry32
let seed = 20261225;
const random = () => {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const chance = (p: number) => random() < p;
const within = (lo: number, hi: number) => lo + (hi - lo) * random();
const pick = <T,>(list: readonly T[]) => list[Math.floor(random() * list.length)];

/** A hook run without a page: its state, refs and effects in order, each call one render with its effects after it */
function runner<A, R>(hook: (a: A) => R): (a: A) => R {
  const internals = (React as unknown as Record<string, { H: unknown }>).__CLIENT_INTERNALS_DO_NOT_USE_OR_WARN_USERS_THEY_CANNOT_UPGRADE;
  const slots: { value: unknown }[] = [];
  return (a) => {
    let at = 0;
    const effects: (() => void)[] = [];
    const slot = (first: () => unknown) => {
      if (at === slots.length) slots.push({ value: first() });
      return slots[at++];
    };
    const dispatcher = {
      useState: (first: unknown) => {
        const s = slot(() => (typeof first === "function" ? (first as () => unknown)() : first));
        return [s.value, (next: unknown) => (s.value = typeof next === "function" ? (next as (v: unknown) => unknown)(s.value) : next)];
      },
      useRef: (first: unknown) => slot(() => ({ current: first })).value,
      useEffect: (run: () => void) => void effects.push(run),
    };
    const before = internals.H;
    const render = () => {
      at = 0;
      internals.H = dispatcher;
      try {
        return hook(a);
      } finally {
        internals.H = before;
      }
    };
    render();
    effects.splice(0).forEach((run) => run());
    const out = render();
    effects.length = 0;
    return out;
  };
}

const texts = (html: string) => [...html.replace(/<!-- -->/g, "").matchAll(/>([^<>]+)</g)].map((m) => m[1]);
const look = mfdLook(false);
const Words: React.FC<{ show: (text: ReturnType<typeof useMfdText>) => React.ReactNode }> = ({ show }) => show(useMfdText());
const render = (show: (text: ReturnType<typeof useMfdText>) => React.ReactNode) =>
  renderToStaticMarkup(React.createElement(I18nProvider, null, React.createElement(Words, { show })));
const plain = (l: LapRecord) => ({ lap: l.lap, timeMs: l.timeMs, sectorsMs: l.sectorsMs, valid: l.valid, wearPct: Number.isFinite(l.wearPct) ? l.wearPct : null, fuelKg: Number.isFinite(l.fuelKg) ? l.fuelKg : null, ersPct: Number.isFinite(l.ersPct) ? l.ersPct : null });

/** Laps of a drive with restarts, seen from its start or not */
const drives = Array.from({ length: 40 }, () => {
  const step = runner(useLapHistory as (t: never) => LapRecord[]);
  const t = {
    runId: 0,
    lapCount: chance(0.8) ? 1 : 4,
    currentLapTimeMs: pick([0, 0, 900, 1000, 45000]),
    lastLapTimeMs: null as number | null,
    lastLapValid: true as boolean | undefined,
    sectorTimesMs: [0, 0, 0],
    tireWearPct: [0, 0, 0, 0],
    fuelKg: 40,
    ersBatteryPercent: 0,
  };
  let seen = "";
  return Array.from({ length: 60 }, (_, k) => {
    t.fuelKg = 40 - ((k * 7) % 31) * 0.37;
    t.ersBatteryPercent = 50 + 41.5 * Math.sin(k * 0.9);
    t.currentLapTimeMs += 1000;
    t.tireWearPct = t.tireWearPct.map((w) => w + (chance(0.3) ? within(0, 1) : 0));
    const what = random();
    if (what < 0.45) {
      t.lapCount += 1;
      t.currentLapTimeMs = 0;
      if (chance(0.95)) t.lastLapTimeMs = Math.round(within(60000, 130000));
      t.lastLapValid = chance(0.8);
      const s1 = chance(0.1) ? 0 : Math.round(within(20000, 40000));
      t.sectorTimesMs = [s1, chance(0.1) ? 0 : Math.round(within(20000, 60000)), Math.round(within(20000, 40000))];
    } else if (what < 0.49) {
      t.runId += 1;
      t.lapCount = 1;
      t.currentLapTimeMs = 0;
      if (chance(0.5)) t.tireWearPct = [0, 0, 0, 0];
    } else if (what < 0.52) t.lapCount += pick([2, -1]);
    // New tyres in the middle of a lap
    else if (what < 0.56) t.tireWearPct = [0, 0, 0, 0];
    const laps = step({ ...t } as never).map(plain);
    const changed = JSON.stringify(laps) !== seen;
    seen = JSON.stringify(laps);
    // Only where they changed
    return { times: { lap: t.lapCount, now: t.currentLapTimeMs, last: t.lastLapTimeMs, counts: t.lastLapValid, sectors: [...t.sectorTimesMs] }, runId: t.runId, wear: [...t.tireWearPct], fuel: t.fuelKg, charge: t.ersBatteryPercent, laps: changed ? laps : null };
  });
});

const someLaps = (): LapRecord[] => {
  // The same lap again, to the thousandth, now and then
  let last: Pick<LapRecord, "timeMs" | "sectorsMs"> | null = null;
  return Array.from({ length: pick([0, 1, 2, 4, 9, 10, 12]) }, (_, i) => {
    const s = [chance(0.1) ? 0 : pick([30000, 31234, 32555]), chance(0.1) ? 0 : pick([40000, 41000.5, 42987]), pick([20000, 20111, 25000])] as [number, number, number];
    const wearPct = chance(0.2) ? NaN : within(0, 3);
    if (!last || !chance(0.3)) last = { timeMs: s[0] + s[1] + s[2] + pick([0, 0, 1500]), sectorsMs: s };
    return { lap: i + 1, ...last, valid: chance(0.75), fuelKg: wearPct, ersPct: wearPct, wearPct };
  });
};

const lists = Array.from({ length: 120 }, () => {
  const laps = someLaps();
  const html = render((text) => React.createElement(StandingsSheet, { t: {} as never, laps, scroll: 0, grid: null, look, text }));
  const rows = html.split('<div class="lc-data flex h-5.75').slice(1).map((r) => r.split("</div>")[0]);
  return {
    laps: laps.map(plain),
    rows: rows.map((r) => ({ texts: texts(r), off: r.startsWith(" ") && r.slice(0, r.indexOf(">")).includes("line-through"), best: [...r.matchAll(/<span class="([^"]*)"/g)].map((m) => m[1].includes("text-lc-best")) })),
    foot: rows.length ? texts(html.slice(html.lastIndexOf("mt-auto"))) : texts(html),
  };
});

const usual = { fuelKg: 40, trackProgress: 0, ersBatteryPercent: 0 };
const tyres = Array.from({ length: 200 }, () => {
  const lo = Math.round(within(50, 100));
  const window: [number, number] = [lo, lo + Math.round(within(5, 30))];
  const hot = chance(0.5);
  const condition = () => (chance(0.5) ? 0 : pick([0.119, 0.12, 0.3, 0.3, Number(within(0, 1).toFixed(3))]));
  const four = <T,>(f: () => T) => [f(), f(), f(), f()];
  const temps = four(() => Math.round(hot ? within(window[0], window[1] + 30) : within(20, window[1])));
  const c = { temp: temps, wearPct: four(() => Math.round(within(0, chance(0.1) ? 120 : 60))), graining: four(condition), blistering: four(condition), flatSpot: four(condition), dirt: four(condition), brake: four(() => Math.round(within(15, 900))) };
  const laps = someLaps();
  const t = {
    ...usual,
    tireTempsC: c.temp,
    tireOptimalTempC: window,
    tireWearPct: c.wearPct,
    tireGrainLevel: c.graining,
    tireBlisterLevel: c.blistering,
    tireFlatSpotSeverity: c.flatSpot,
    tireDirtyLevel: c.dirt,
    brakeTempsC: c.brake,
    tirePressuresPsi: [25, 25, 25, 25],
    tireOptimalPsi: [25, 25, 25, 25],
  } as never;
  const html = render((text) => React.createElement(TyresSheet, { t, fuel: fuelStrategy(t, laps, 5000), look, text }));
  const cards = html.split('<div class="flex min-w-0 items-center gap-1.5').slice(1);
  return {
    window,
    corners: c,
    laps: laps.map(plain),
    title: texts(html)[0],
    cards: cards.map((h) => {
      const all = texts(h);
      return { tread: all.find((x) => x.includes("tread")), brakes: all.find((x) => x.startsWith("brakes")), worst: /lc-chip-text px-1 text-\[8px\][^>]*>([^<]*)</.exec(h)?.[1] ?? "" };
    }),
    foot: texts(html.slice(html.lastIndexOf("mt-auto"))),
    tooHot: html.slice(html.lastIndexOf("mt-auto")).includes("text-lc-caution"),
  };
});

/** The closed menu's own line on each tab: its texts after the menu's name */
const nav = { value: "null" };
(globalThis as Record<string, unknown>).window = { localStorage: { getItem: (k: string) => (k === "lc.mfd" ? nav.value : null), setItem: () => {} }, addEventListener: () => {}, removeEventListener: () => {} };
const closed = Array.from({ length: 80 }, () => {
  const temps = Array.from({ length: 4 }, () => Math.round(within(20, 130)));
  const wear = Array.from({ length: 4 }, () => Math.round(within(0, 60)));
  const tuner = { tcLevel: pick([0, 1, 5, 12]), tc2Level: pick([1, 6, 12]), tcSlipAngleLevel: 0, absAllowed: true, absLevel: pick([0, 3, 12]), brakeBiasPct: Number(within(45, 75).toFixed(1)), engineMap: 2, ersMode: "RAC", hasErs: false, motorDeployKw: null, regenKw: null };
  const t = { ...usual, runId: 0, lapCount: 1, currentLapTimeMs: 0, lastLapTimeMs: null, sectorTimesMs: [0, 0, 0], tireTempsC: temps, tireWearPct: wear, liveTuner: tuner } as never;
  const line = (tab: string, sheet: string) => {
    nav.value = JSON.stringify({ tab, sheet });
    return texts(renderToStaticMarkup(React.createElement(I18nProvider, null, React.createElement(MultiPageMfd, { telemetry: t, tracker: null, trackLengthM: 5000, compound: "soft", defaultFolded: true }))));
  };
  return { temps, wear, tuner: { tcLevel: tuner.tcLevel, tc2Level: tuner.tc2Level, absLevel: tuner.absLevel, brakeBiasPct: tuner.brakeBiasPct, engineMap: 2 }, car: line("car", "rel"), rel: line("info", "rel"), stnd: line("info", "stnd"), tyre: line("info", "tyre") };
});

/** The battery and the fuel: their texts from top to bottom, and the colours of the ones that change */
const energy = Array.from({ length: 300 }, () => {
  const battery = chance(0.85);
  const fuelInUse = !battery || chance(0.5);
  const kind = pick(["ers", "deploy", "none"]);
  const capped = chance(0.7);
  const racing = chance(0.6);
  const lap = pick([1, 3, 7]);
  const progress = within(0, 1);
  const t = {
    ersBatteryPercent: chance(0.2) ? pick([0, 4.9, 5, 100]) : within(0, 100),
    fuelKg: chance(0.1) ? 0 : Math.round(within(0.5, 60) * 100) / 100,
    trackProgress: progress,
    ...(kind === "ers" && capped ? { ersDeployLeftJ: pick([0, 49_999, 50_000, within(0, 4e6)]) } : {}),
    ...(kind === "ers" && capped && chance(0.7) ? { ersRechargeLeftJ: pick([0, 49_999, within(0, 8.5e6)]), ersRechargeLimitJ: pick([8_500_000, 9_000_000, 7_000_000]) } : {}),
    ...(racing ? { race: { totalLaps: chance(0.85) ? pick([5, 12, 40]) : 0, lap, standings: chance(0.5) ? [{ isPlayer: true, raceDistM: (lap - 1 + progress) * 5000 - 80 }] : [] } } : {}),
  } as never as { ersBatteryPercent: number; fuelKg: number; trackProgress: number };
  const laps = Array.from({ length: pick([0, 0, 1, 2, 3, 6]) }, (_, i) => {
    const unseen = chance(0.15);
    return { lap: i + 1, timeMs: 90000, sectorsMs: [30000, 30000, 30000] as [number, number, number], valid: true, fuelKg: unseen ? NaN : chance(0.1) ? 0 : within(0, 4), ersPct: unseen ? NaN : !battery ? 0 : chance(0.2) ? pick([0, 0.04, 0.05]) : within(-5, 20), wearPct: unseen ? NaN : 1 };
  });
  const tuner = { hasErs: kind === "ers", ersMode: pick(["CHR", "LIC", "BAL", "RAC", "PSH"]), motorDeployKw: kind === "deploy" ? 120 : null } as never;
  const fuel = fuelStrategy(t as never, laps, 5000);
  const html = render((text) => React.createElement(EnergySheet, { t: t as never, tuner, fuel, battery, fuelInUse, look, text }));
  const foot = html.slice(html.lastIndexOf("mt-auto"));
  return { t, mode: kind === "ers" ? (tuner as { ersMode: string }).ersMode : kind, battery, fuelInUse, lapsToGo: fuel.raceLapsLeft, laps: laps.map(plain), texts: texts(html), tones: [foot.includes("text-lc-gain") ? "good" : foot.includes("text-lc-caution") ? "caution" : "", html.slice(0, html.lastIndexOf("mt-auto")).split("text-lc-caution").length - 1] };
});

process.stdout.write(`${JSON.stringify({ drives, lists, tyres, closed, energy })}\n`);
