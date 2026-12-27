/**
 * What the web version's tyre and brake card shows (`TyreBrakeGrid` in TyreBrakeWidget.tsx, the Garage's "Tyres and
 * brakes now"), for `tests/tyre_card_test.cpp` to compare `hud/tyre_card` with: made-up telemetry of four corners
 * rendered to HTML with React, as in the browser, and each corner's shown parts read back out of it; and the
 * temperature and pressure formats in every unit, which the server render can't reach (it takes the default units).
 * From the repository's root:
 *
 *   npx tsx native/tools/tyre-card-reference.ts > native/tests/tyre_card_reference.json
 */
import "./css-stub";
import React from "react";
import { renderToStaticMarkup } from "react-dom/server";
import { TyreBrakeGrid } from "../../src/components/hud/TyreBrakeWidget";
import { formatPressureDeltaPsi, formatPressurePsi, formatTemp } from "../../src/components/hud/hud-format";
import { I18nProvider } from "../../src/i18n/I18nProvider";
import type { UnitSettings } from "../../src/lib/settings/units";

// mulberry32
let seed = 20261222;
const random = () => {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const chance = (p: number) => random() < p;
const within = (lo: number, hi: number) => lo + (hi - lo) * random();
const pick = <T,>(list: readonly T[]) => list[Math.floor(random() * list.length)];
/** Odd numbers a reading might be */
const ODD = [NaN, 0, -0, -1, 0.5, 1e9, -1e9, Infinity, -Infinity, 0.12, 0.119, 0.97, 0.969];
/** A reading: mostly about where it usually is, rounded as the telemetry rounds, at times an odd one */
const reading = (lo: number, hi: number, places: number) =>
  chance(0.04) ? pick(ODD) : Math.round(within(lo, hi) * 10 ** places) / 10 ** places;

interface Corner {
  temp: number;
  bands: number[];
  wearPct: number;
  flatSpot: number;
  graining: number;
  blistering: number;
  dirt: number;
  psi: number;
  bestPsi: number;
  brake: number;
  brakeCore: number;
  padGrip: number;
}

function corner(window: [number, number]): Corner {
  const temp = reading(window[0] - 70, window[1] + 40, 0);
  const near = () => (chance(0.1) ? reading(-20, 200, 0) : Number.isFinite(temp) ? Math.round(temp + within(-15, 15)) : temp);
  const condition = () => (chance(0.6) ? 0 : chance(0.1) ? pick([0.12, 0.119, 0.1199, 1, 1.5]) : reading(0, 1.2, 3));
  const bestPsi = chance(0.05) ? pick(ODD) : pick([22, 23.5, 25, 26, 27.5, 30]);
  const brake = reading(-10, 1300, 0);
  return {
    temp,
    bands: [near(), near(), near()],
    wearPct: chance(0.1) ? pick([0, 35, 65, 94, 100, 120]) : reading(0, 110, 0),
    flatSpot: condition(),
    graining: condition(),
    blistering: condition(),
    dirt: condition(),
    psi: Number.isFinite(bestPsi) && chance(0.9) ? Math.round((bestPsi + within(-4, 4)) * 10) / 10 : reading(0, 40, 1),
    bestPsi,
    brake,
    brakeCore: Number.isFinite(brake) && chance(0.9) ? Math.round(brake + within(-150, 50)) : reading(-10, 1300, 0),
    padGrip: chance(0.5) ? 1 : chance(0.1) ? pick([0.97, 0.969, 0.5]) : reading(0.3, 1, 3),
  };
}

function telemetryOf(corners: Corner[], window: [number, number]) {
  const each = <K extends keyof Corner>(key: K) => corners.map((c) => c[key]);
  return {
    tireTempsC: each("temp"),
    tireBandTempsC: each("bands"),
    tireWearPct: each("wearPct"),
    tireFlatSpotSeverity: each("flatSpot"),
    tireGrainLevel: each("graining"),
    tireBlisterLevel: each("blistering"),
    tireDirtyLevel: each("dirt"),
    tirePressuresPsi: each("psi"),
    tireOptimalPsi: each("bestPsi"),
    brakeTempsC: each("brake"),
    brakeCoreTempsC: each("brakeCore"),
    brakePadMuFactor: each("padGrip"),
    tireOptimalTempC: window,
  };
}

const one = (text: string, re: RegExp, what: string) => {
  const m = re.exec(text);
  if (!m) throw new Error(`no ${what} in ${text}`);
  return m;
};

/** One corner's shown parts, as its HTML has them */
function shownCorner(html: string) {
  const fills = [...html.matchAll(/transform:scaleY\(([^)]*)\);background-color:([^"]*)"/g)];
  if (fills.length !== 4) throw new Error(`${fills.length} fills in ${html}`);
  const life = one(html, /style="color:var\(--color-lc-(\w+)\)" title="Tread life">([^<]*)</, "life");
  const temp = one(html, /leading-tight text-\[14px\]" style="color:([^"]*)">([^<]*)</, "temperature");
  const pressure = one(html, /title="Pressure \(\w+\)">([^<]*)<span[^>]*style="color:var\(--color-lc-(\w+)\)">\(([^)]*)\)</, "pressure");
  const brake = one(html, /text-lc-slate"><span style="color:([^"]*)">([^<]*)<\/span>(?:<span class="ms-1 text-lc-caution">([^<]*)<\/span>)?/, "brake");
  const letters = one(html, /tracking-normal"[^>]*><span>(\w+)<\/span><span>(\w+)<\/span><span>(\w+)<\/span>/, "tread letters");
  return {
    edge: one(html, /border-color:([^"]*)"/, "edge")[1],
    bands: fills.slice(0, 3).map((f) => f[2]),
    treadFill: fills[0][1],
    letters: letters.slice(1, 4).join(""),
    flatSpot: /top-\[38%\][^"]*" style="[^"]*opacity:([^"]*)"/.exec(html)?.[1] ?? null,
    brakeFill: fills[3][1],
    brakeColour: fills[3][2],
    coreTick: /translateY\(([^%]*)%\)/.exec(html)?.[1] ?? null,
    life: life[2],
    lifeTone: life[1],
    temperature: temp[2],
    temperatureColour: temp[1],
    pressure: pressure[1],
    pressureDelta: pressure[3],
    deltaTone: pressure[2],
    brake: brake[2],
    brakeText: brake[1],
    padGrip: brake[3] ?? "",
    conditions: [...html.matchAll(/tracking-\[0\.1em\] ">([^<]*)<\/span>/g)].map((m) => m[1]),
  };
}

function cardCase() {
  const lo = chance(0.05) ? pick([0, -10, 85]) : Math.round(within(40, 110));
  const window: [number, number] = [lo, chance(0.05) ? lo : lo + Math.round(within(5, 40))];
  const corners = [0, 1, 2, 3].map(() => corner(window));
  const t = telemetryOf(corners, window);
  const html = renderToStaticMarkup(
    React.createElement(I18nProvider, null, React.createElement(TyreBrakeGrid, { t: t as never, compound: "soft", dense: true })),
  ).replace(/<!-- -->/g, "");
  const cards = html.split('<div class="flex min-w-0 items-start gap-2 rounded-lc-row').slice(1);
  if (cards.length !== 4) throw new Error(`${cards.length} corners`);
  return {
    window,
    corners,
    shown: {
      window: one(html, /lc-data text-\[10px\]" style="color:var\(--color-lc-ideal\)">([^<]*)</, "window")[1],
      corners: cards.map(shownCorner),
    },
  };
}

const UNITS: UnitSettings[] = (["c", "f"] as const).flatMap((temperature) =>
  (["bar", "psi"] as const).map((pressure) => ({ speed: "kmh", temperature, pressure }) as UnitSettings),
);

function formatCase() {
  const x = chance(0.1) ? pick(ODD) : chance(0.3) ? Math.round(within(-300, 1500)) + pick([0, 0.5, -0.5]) : within(-50, 1200) * pick([1, 0.01, 0.1]);
  return {
    x,
    shown: UNITS.map((u) => [formatTemp(x, u), formatTemp(x, u, true), formatPressurePsi(x, u), formatPressureDeltaPsi(x, u)]),
  };
}

const replacer = (_: string, v: unknown) =>
  typeof v === "number" && !Number.isFinite(v) ? { number: String(v) } : Object.is(v, -0) ? { number: "-0" } : v;
const cards = Array.from({ length: 1000 }, cardCase);
const formats = Array.from({ length: 3000 }, formatCase);
process.stdout.write(`${JSON.stringify({ units: UNITS, cards, formats }, replacer)}\n`);
