/**
 * The web version's in-car menu (the MFD), for `tests/mfd_test.cpp` (input/mfd, input/extra_switches) and
 * `tests/tuner_presets_test.cpp` (content/tuner_presets, the presets in the settings file): made-up cars' dials with
 * their steps, bars and texts (those of hybrids in a list of their own); runs of presses; buttons held and let go, frame by frame; typed characters; a car's
 * extra switches; presets, whole and broken; and the Pit tab's presses and plans. Cars whose
 * battery has modes are in lists of their own too. From the repository's root:
 *
 *   npx tsx native/tools/mfd-reference.ts > native/tests/mfd_reference.json
 */
import "./css-stub";
import { dialText } from "../../src/components/hud/mfd/CarTab";
import type { MfdText } from "../../src/components/hud/mfd/text";
import * as B from "../../src/lib/input/bindings";
import { pressExtraSwitch, setPanels, shutPanelsWhenMoving, type ExtraSlot } from "../../src/lib/input/extra-switches";
import { MfdPageButton, MfdRepeatController, PIT_COMPOUNDS } from "../../src/lib/input/mfd-input";
import { carDials, defaultPitPlans, dialFill, dialStep, fitPitPlans, matchingPlan, mfdPress, PIT_ROWS, pitStep, restingNav, type MfdContext, type MfdPress, type PitPlan } from "../../src/lib/input/mfd-tabs";
import { captureLiveTunerPreset, DEFAULT_LIVE_TUNER_PRESETS, matchingLiveTunerPresetIndex, resolveLiveTunerPresetPatch, sanitizeLiveTunerPresets } from "../../src/lib/sim/live-tuner-presets";
import words from "../../src/i18n/messages/en/hud.json";
import type { LiveTunerState, PitStrategyState } from "../../src/types/f1";

/** mulberry32 from a fixed seed: the runs are written out with their answers, so any repeatable chance will do */
let seed = 0x3fd00825;
function within(lo: number, hi: number): number {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = seed;
  t = Math.imul(t ^ (t >>> 15), t | 1);
  t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
  return lo + (((t ^ (t >>> 14)) >>> 0) / 4294967296) * (hi - lo);
}
const chance = (share: number) => within(0, 1) < share;
const pick = <T>(list: readonly T[]): T => list[Math.floor(within(0, list.length))];
const whole = (lo: number, hi: number) => (chance(0.25) ? pick([lo, hi]) : Math.floor(within(lo, hi + 1)));

const maps = words.mfd.car.engineMaps;
const text = {
  off: words.mfd.car.off,
  custom: words.mfd.car.custom,
  ersModes: { CHR: words.mfd.car.ersModes.charge, LIC: words.mfd.car.ersModes.lowSpeed, BAL: words.mfd.car.ersModes.balanced, RAC: words.mfd.car.ersModes.race, PSH: words.mfd.car.ersModes.attack },
  engineMaps: [maps.quali, maps.race, maps.smooth, maps.lean, maps.wet],
  tx: (key: string, values: Record<string, unknown>) => {
    if (key === "car.kw") return words.mfd.car.kw.replace("{kw}", String(values.kw));
    if (key !== "car.map") throw new Error(key);
    return words.mfd.car.map.replace("{map}", String(values.map)).replace("{name}", String(values.name));
  },
} as unknown as MfdText;

function tuner(): LiveTunerState {
  return {
    tcLevel: whole(0, 12),
    tc2Level: whole(1, 12),
    tcSlipAngleLevel: whole(0, 12),
    hasTcSlipAngle: chance(0.4),
    hasCockpitDiff: chance(0.4),
    motorDeployKw: null,
    regenKw: null,
    motorDeployStepsKw: [],
    regenStepsKw: [],
    absAllowed: true,
    absLevel: whole(0, 12),
    brakeBiasPct: chance(0.3) ? pick([45, 46.9, 47, 47.3, 74.8, 75, 75.2, 88, 0]) : Number(within(45, 78).toFixed(1)),
    brakeMigrationPct: Number(within(0, 6).toFixed(1)),
    diffEntry: whole(1, 12),
    diffMid: whole(1, 12),
    diffExit: whole(1, 12),
    diffActivePhase: "MID",
    diffLockingTorqueNm: 0,
    engineMap: whole(1, 5),
    ersMode: "RAC",
    hasErs: false,
    tcCutFraction: 0,
    absCutPerWheel: [0, 0, 0, 0],
    mgukGearClipFraction: 1,
  };
}
/** Its dials as the port has them: none for what the car lacks */
const dialsOf = (t: LiveTunerState) => ({
  tcLevel: t.tcLevel,
  tc2Level: t.tc2Level,
  absLevel: t.absLevel,
  brakeBiasPct: t.brakeBiasPct,
  brakeMigrationPct: t.brakeMigrationPct,
  engineMap: t.engineMap,
  ...(t.hasErs ? { ersMode: t.ersMode } : {}),
  ...(t.hasTcSlipAngle ? { tcSlipAngleLevel: t.tcSlipAngleLevel } : {}),
  ...(t.hasCockpitDiff ? { diffEntry: t.diffEntry, diffMid: t.diffMid, diffExit: t.diffExit } : {}),
});

const cars = Array.from({ length: 160 }, () => {
  const t = tuner();
  const presets = chance(0.7) ? 4 : 0;
  return {
    tuner: dialsOf(t),
    presets: presets > 0,
    dials: carDials(t, presets).map((d) => ({
      ...d,
      steps: [dialStep(t, d.id, -1), dialStep(t, d.id, 1)],
      fill: dialFill(t, d.id),
      text: d.id === "mps" ? "" : dialText(d.id, t, text, null),
    })),
  };
});

const PRESSES: MfdPress[] = ["up", "down", "left", "right", "page", "toggle"];
const navRunsOf = (length: number, sheets: MfdContext["sheets"]) => Array.from({ length }, (_, r) => {
  const ctx: MfdContext = { pit: false, sheets, carRows: r === 0 ? 0 : whole(1, 11), scrollMin: 0, scrollMax: 0 };
  let nav = restingNav(chance(0.5));
  const folded = nav.folded;
  const steps = Array.from({ length: 60 }, () => {
    // Another car now and then: its list may be shorter than where the cursor is
    if (r > 0 && chance(0.05)) ctx.carRows = whole(1, 11);
    const press = chance(0.7) ? pick(PRESSES.slice(0, 4)) : pick(PRESSES);
    const done = mfdPress(nav, press, ctx);
    nav = done.nav;
    if (done.effect && (done.effect.kind !== "dial" || done.effect.row !== nav.carRow)) throw new Error("not the cursor's dial");
    return [ctx.carRows, press, nav.folded, nav.tab, nav.carRow, nav.sheet, done.effect ? (done.effect as { dir: number }).dir : 0];
  });
  return { folded, sheets, steps };
});
const navRuns = navRunsOf(40, ["rel", "stnd", "tyre"]);

/** [ms, active, held, pressed, the ways that fire, the menu's button] */
const BUTTONS = ["mfdUp", "mfdDown", "mfdPrev", "mfdNext", "mfdPage"] as const;
const buttonRuns = Array.from({ length: 12 }, () => {
  const repeat = new MfdRepeatController();
  const page = new MfdPageButton();
  const held = new Set<B.PadAction>();
  let now = within(0, 5000);
  let active = true;
  return Array.from({ length: 220 }, () => {
    now += pick([4, 8, 16.7, 33, 95, 200]);
    if (chance(0.03)) active = !active;
    const pressed = new Set<B.PadAction>();
    for (const b of BUTTONS)
      if (chance(held.has(b) ? 0.06 : 0.05)) {
        if (held.has(b)) held.delete(b);
        else {
          held.add(b);
          pressed.add(b);
        }
      } else if (chance(0.01)) pressed.add(b); // Let go within the frame
    return [now, active, [...held], [...pressed], repeat.update(pressed, held, now, active), page.update(pressed.has("mfdPage"), held.has("mfdPage"), now, active)];
  });
});

const CODES = ["Equal", "Minus", "Comma", "Period", "ArrowUp", "ArrowLeft", "KeyA", "Digit6", "Slash"];
const typed = Array.from({ length: 600 }, () => {
  const keys = structuredClone(B.DEFAULT_KEY_BINDINGS);
  for (const dial of B.MFD_DIAL_KEYS) if (chance(0.7)) keys[dial] = chance(0.5) ? [B.ORIGINAL_MFD_DIALS[dial].code] : Array.from({ length: whole(0, 3) }, () => pick(CODES));
  const character = pick(["=", "+", "-", "_", ",", "<", ".", ">", "a", "", "ArrowUp"]);
  const code = pick(CODES);
  return { keys: Object.fromEntries(B.MFD_DIAL_KEYS.map((d) => [d, keys[d]])), character, code, dial: B.dialForCharacter(keys, character, code) };
});
const labels = B.MFD_DIAL_KEYS.flatMap((d) => CODES.map((c) => [d, c, B.originalDialLabel(d, c) ?? ""]));

const SLOTS: readonly ExtraSlot[] = ["a", "b", "c", "d", "e", "f", "g", "h"];
const switchRuns = Array.from({ length: 30 }, () => {
  const on = Object.fromEntries(SLOTS.map((s) => [s, chance(0.2)])) as Record<ExtraSlot, boolean>;
  const extraSlots = SLOTS.filter(() => chance(0.6));
  const panelSlots = extraSlots.filter(() => chance(0.5));
  for (const s of SLOTS) if (!extraSlots.includes(s)) on[s] = false;
  const car = { extraSlots, panelSlots, extraSwitchOn: (s: ExtraSlot) => on[s], setExtraSwitch: (s: ExtraSlot, v: boolean) => void (on[s] = v) };
  const start = SLOTS.map((s) => on[s]);
  const steps = Array.from({ length: 50 }, () => {
    const speed = chance(0.3) ? pick([0, 3, 3.01, -3, -3.5, 8, 8.01, -8.2]) : within(-10, 20);
    const kind = pick(["press", "press", "move", "shut"]);
    const slot = pick(SLOTS);
    let answer: boolean | null = null;
    if (kind === "press") answer = pressExtraSwitch(car, slot, speed);
    else if (kind === "move" && !(speed !== speed)) shutPanelsWhenMoving(car, speed);
    else if (kind === "shut" && chance(0.3)) setPanels(car, false);
    else return ["none", 0, 0, null, SLOTS.map((s) => on[s])];
    return [kind, SLOTS.indexOf(slot), speed, answer, SLOTS.map((s) => on[s])];
  });
  return { there: SLOTS.map((s) => extraSlots.includes(s)), opens: SLOTS.map((s) => panelSlots.includes(s)), start, steps };
});

const FIELDS = ["tcLevel", "tc2Level", "tcSlipAngleLevel", "absLevel", "brakeBiasPct", "brakeMigrationPct", "diffEntry", "diffMid", "diffExit", "engineMap", "motorDeployKw", "regenKw", "driveMode", "ersMode", "other"];
const odd = () => pick<unknown>([null, true, "", "4", " ", [], {}, [1], "  x ", -1, 1e9]);
function rawPreset(): unknown {
  if (chance(0.15)) return odd();
  const patch: Record<string, unknown> = {};
  for (const f of FIELDS)
    if (chance(0.35)) patch[f] = chance(0.15) ? odd() : f === "ersMode" ? pick(["PSH", " rac ", "bal", "XXX", "CHR", "LICE"]) : pick([within(-3, 15), Math.floor(within(0, 13)), within(40, 90), 2.5, 56.25, 1200]);
  const out: Record<string, unknown> = {};
  if (chance(0.9)) out.patch = chance(0.05) ? odd() : patch;
  if (chance(0.7)) out.name = chance(0.2) ? odd() : pick(["Monza", "  Night  stint ", "Ein sehr langer Name für die Nacht", "\u00a0Regen\u3000", "Été", "12345678901234567890!"]);
  if (chance(0.7)) out.shortLabel = chance(0.2) ? odd() : pick(["wet", " night ", "ß1", "été", "ABCDE", "q"]);
  if (chance(0.7)) out.tcScale = pick([2, 2, 2, 1, "2", null]);
  if (chance(0.7)) out.absScale = pick([2, 2, 2, 1, true]);
  if (chance(0.3)) out.id = "mine";
  return out;
}
/** A single-seater, whose battery has modes */
function formulaCar(): LiveTunerState {
  return { ...tuner(), hasErs: true, ersMode: pick(["CHR", "LIC", "BAL", "RAC", "PSH"]) };
}
const filesOf = (length: number, formula: boolean) => Array.from({ length }, (_, i) => {
  const raw = i === 0 ? undefined : chance(0.06) ? odd() : Array.from({ length: pick([0, 1, 3, 4, 4, 4, 4, 6]) }, rawPreset);
  const presets = sanitizeLiveTunerPresets(raw);
  const t = formula ? formulaCar() : tuner();
  // Often at one of them
  if (chance(0.7)) {
    const at = resolveLiveTunerPresetPatch(pick(presets), t);
    Object.assign(t, at);
    if (chance(0.3)) t.brakeBiasPct = Number((t.brakeBiasPct + 0.1).toFixed(1));
  }
  const at = matchingLiveTunerPresetIndex(presets, t);
  return {
    raw: raw === undefined ? null : raw,
    presets,
    tuner: dialsOf(t),
    at,
    puts: presets.map((p) => resolveLiveTunerPresetPatch(p, t)),
    captured: captureLiveTunerPreset(t, presets[i % 4]),
  };
});
const files = filesOf(400, false);

/** With a pit lane, which goes away now and then: [dials, there is one, press, folded, tab, row, the Pit tab's, sheet, turned, how far the standings scroll, and are] */
const pitRuns = Array.from({ length: 40 }, () => {
  const ctx: MfdContext = { pit: chance(0.9), sheets: ["rel", "stnd", "tyre"], carRows: whole(1, 11), scrollMin: 0, scrollMax: 0 };
  let nav = restingNav(false);
  return Array.from({ length: 80 }, () => {
    if (chance(0.03)) ctx.pit = !ctx.pit;
    if (chance(0.05)) {
      ctx.scrollMin = -whole(0, 4);
      ctx.scrollMax = whole(0, 4);
    }
    const press = chance(0.8) ? pick(PRESSES.slice(0, 4)) : pick(["page", "page", "toggle"] as MfdPress[]);
    const done = mfdPress(nav, press, ctx);
    nav = done.nav;
    if (done.effect?.kind === "pit" && done.effect.row !== PIT_ROWS[nav.pitRow]) throw new Error("not the cursor's row");
    return [ctx.carRows, ctx.pit, press, nav.folded, nav.tab, nav.carRow, nav.pitRow, nav.sheet, done.effect ? done.effect.dir : 0, ctx.scrollMin, ctx.scrollMax, nav.scroll];
  });
});
const planRuns = Array.from({ length: 40 }, (_, r) => {
  const own = (): PitPlan => ({ compound: pick(PIT_COMPOUNDS), repair: chance(0.7) });
  let plans = r === 0 ? defaultPitPlans(PIT_COMPOUNDS) : [own(), own(), own()];
  let orders: PitStrategyState = { nextCompound: pick(PIT_COMPOUNDS), repairDamage: chance(0.7), boxRequested: false };
  const start = { plans, orders };
  const steps = Array.from({ length: 60 }, () => {
    const row = pick(PIT_ROWS);
    const dir = chance(0.5) ? 1 : -1;
    const done = pitStep(row, dir, orders, plans, PIT_COMPOUNDS);
    if (done.patch) orders = { ...orders, ...done.patch };
    if (done.plans) plans = done.plans;
    return { row: PIT_ROWS.indexOf(row), dir, changed: done.patch !== null, orders, plans, at: matchingPlan(plans, orders) };
  });
  return { start, steps };
});
const keptPlans = Array.from({ length: 80 }, (_, i) => {
  const raw = i === 0 ? null : Array.from({ length: pick([0, 1, 2, 3, 3, 5]) }, () => ({ compound: pick([...PIT_COMPOUNDS, "supersoft", "slick"]), repair: chance(0.6) }));
  return { raw, plans: fitPitPlans(raw as PitPlan[] | null, PIT_COMPOUNDS) };
});

// As with the GT-Like layout, which adds a sheet
navRuns.push(...navRunsOf(12, ["rel", "stnd", "tyre", "radar"]));

// A hybrid's two dials go by the car's own steps
const hybrids = Array.from({ length: 80 }, (_, i) => {
  const t = tuner();
  const steps = () => (chance(0.15) ? pick([[], [120]]) : Array.from({ length: whole(2, 6) }, () => whole(0, 20) * 10).sort((a, b) => a - b).filter((s, k, all) => s !== all[k - 1]));
  t.motorDeployStepsKw = i === 0 ? [0, 50, 90] : steps();
  t.regenStepsKw = i === 0 ? [0, 50, 100, 150] : steps();
  const at = (of: number[]) => (of.length && chance(0.8) ? pick(of) : chance(0.1) ? 33.5 : whole(0, 220));
  t.motorDeployKw = at(t.motorDeployStepsKw);
  t.regenKw = at(t.regenStepsKw);
  return {
    tuner: { ...dialsOf(t), motorDeployKw: t.motorDeployKw, regenKw: t.regenKw },
    steps: [t.motorDeployStepsKw, t.regenStepsKw],
    presets: true,
    dials: carDials(t, 4).map((d) => ({
      ...d,
      steps: [dialStep(t, d.id, -1), dialStep(t, d.id, 1)],
      fill: dialFill(t, d.id),
      text: d.id === "mps" ? "" : dialText(d.id, t, text, null),
    })),
  };
});

// And the battery's sheet, with a single-seater
navRuns.push(...navRunsOf(12, ["rel", "stnd", "tyre", "energy"]), ...navRunsOf(6, ["rel", "stnd", "tyre", "energy", "radar"]));
const formulas = Array.from({ length: 40 }, () => {
  const t = formulaCar();
  return {
    tuner: dialsOf(t),
    presets: true,
    dials: carDials(t, 4).map((d) => ({
      ...d,
      steps: [dialStep(t, d.id, -1), dialStep(t, d.id, 1)],
      fill: dialFill(t, d.id),
      text: d.id === "mps" ? "" : dialText(d.id, t, text, null),
    })),
  };
});
const formulaFiles = filesOf(100, true);

console.log(JSON.stringify({ hybrids, formulas, formulaFiles, tool: `mfd-reference.ts with Node ${process.versions.node}`, words: words.mfd.car.dials, cars, navRuns, buttonRuns, typed, labels, switchRuns, usual: DEFAULT_LIVE_TUNER_PRESETS, files, pitRuns, planRuns, keptPlans }));
