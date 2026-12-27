/**
 * What the web version's warnings at the top centre of the HUD do over made-up drives, for
 * `tests/hud_notices_test.cpp` to compare `hud/hud_notices` with: fingerprints of the wrong-way notice, the low-fuel
 * notice and the fuel used per lap. The last is a React hook inside the HUD's own provider, which runs here on a small
 * stand-in for React's hooks. From the repository's root:
 *
 *   npx tsx native/tools/hud-notices-reference.ts > native/tests/hud_notices_reference.inc
 */
import "./css-stub";
import React from "react";
import { HudRunProvider } from "../../src/components/hud/styles/third-party-parts";
import { fuelLapsOnBoard, LowFuelWatch, lowFuelLevel } from "../../src/lib/sim/low-fuel";
import { goingWrongWay, WrongWayDetector } from "../../src/lib/sim/wrong-way";
import type { CarTelemetry } from "../../src/types/f1";
import { around, inputAt, printFingerprints, within } from "./fingerprint";

const COUNT = 100000;
const NONE = -1e300;
const chance = (share: number) => within(0, 1) < share;
const levelOf = (level: string | null) => (level === null ? 0 : level === "low" ? 1 : 2);

/** The car over a made-up drive: forwards, backwards, turned round and put elsewhere, the clock with its gaps */
function wrongWayDrive(): number[] {
  const watch = new WrongWayDetector();
  const lapLengthM = chance(0.05) ? around(-10, 10) : within(300, 6000);
  const out: number[] = [];
  let nowMs = within(0, 1e6);
  let s = within(0, 1) * lapLengthM;
  let speed = within(-60, 60);
  let onRoad = true;
  let active = true;
  let runId = 0;
  const steps = Math.floor(within(100, 1500));
  for (let k = 0; k < steps; k++) {
    let dt = within(4, 50);
    if (chance(0.003)) dt = within(900, 1100);
    if (chance(0.001)) dt = -dt;
    nowMs += dt;
    if (chance(0.006)) speed = within(-60, 60);
    if (chance(0.004)) speed = within(-8, 1);
    if (chance(onRoad ? 0.002 : 0.05)) onRoad = !onRoad;
    if (chance(active ? 0.001 : 0.05)) active = !active;
    if (chance(0.0005)) runId++;
    s += (speed * dt) / 1000;
    if (chance(0.001)) s += within(-300, 300);
    if (s >= lapLengthM) s -= lapLengthM;
    if (s < 0) s += lapLengthM;
    const lapDistM = chance(0.0005) ? around(-10, lapLengthM) : s;
    const speedMs = chance(0.5) ? speed : Math.abs(speed);
    out.push(watch.update({ nowMs, lapDistM, lapLengthM, speedMs, onRoad, active, runId }) ? 1 : 0);
  }
  return out;
}

/** The fuel going down and up again, with a use per lap that is measured now and then */
function lowFuelDrive(): number[] {
  const watch = new LowFuelWatch();
  const out: number[] = [];
  let nowMs = within(0, 1e6);
  let perLapKg: number | null = chance(0.3) ? null : within(0.5, 4);
  let fuelKg = within(0, 3) * (perLapKg ?? 2);
  let runId = 0;
  let lapsToGo: number | null = null;
  let active = true;
  const steps = Math.floor(within(100, 1500));
  for (let k = 0; k < steps; k++) {
    nowMs += chance(0.002) ? around(-7000, 7000) : within(4, 200);
    fuelKg -= within(0, 0.01);
    if (chance(0.005)) fuelKg += within(0, 4);
    if (chance(0.005)) perLapKg = chance(0.2) ? null : chance(0.1) ? around(-0.02, 0.03) : within(0.5, 4);
    if (chance(0.001)) runId++;
    if (chance(0.01)) lapsToGo = chance(0.5) ? null : within(0, 2);
    if (chance(active ? 0.001 : 0.05)) active = !active;
    const notice = watch.update({ nowMs, fuelKg, perLapKg, runId, lapsToGo, active });
    out.push(levelOf(notice?.level ?? null), notice ? notice.lapsLeft : NONE);
  }
  return out;
}

/** React's hooks, as far as `HudRunProvider` needs them: effects run after a render, which goes again if they set state */
function mounted<P>(component: (props: P) => React.ReactNode): (props: P) => React.ReactNode {
  interface Cell {
    value?: unknown;
    deps?: readonly unknown[];
  }
  const cells: Cell[] = [];
  let at = 0;
  let again = false;
  let effects: (() => void)[] = [];
  const cell = (first: () => unknown): Cell => (cells[at++] ??= { value: first() }) && cells[at - 1];
  const changed = (c: Cell, deps?: readonly unknown[]) => !deps || !c.deps || deps.some((d, i) => !Object.is(d, c.deps?.[i]));
  const hooks = {
    useState(first: unknown) {
      const c = cell(() => (typeof first === "function" ? first() : first));
      const set = (next: unknown) => {
        const value = typeof next === "function" ? next(c.value) : next;
        if (!Object.is(value, c.value)) again = true;
        c.value = value;
      };
      return [c.value, set];
    },
    useRef: (first: unknown) => cell(() => ({ current: first })).value,
    useMemo(make: () => unknown, deps?: readonly unknown[]) {
      const c = cell(() => undefined);
      if (changed(c, deps)) Object.assign(c, { value: make(), deps });
      return c.value;
    },
    useEffect(run: () => void, deps?: readonly unknown[]) {
      const c = cell(() => undefined);
      if (!changed(c, deps)) return;
      c.deps = deps;
      effects.push(run);
    },
    useContext: (context: { _currentValue: unknown }) => context._currentValue,
  };
  const internals = (React as unknown as Record<string, { H: unknown }>).__CLIENT_INTERNALS_DO_NOT_USE_OR_WARN_USERS_THEY_CANNOT_UPGRADE;
  return (props) => {
    for (let pass = 0; pass < 10; pass++) {
      at = 0;
      again = false;
      effects = [];
      const before = internals.H;
      internals.H = hooks;
      const drawn = component(props);
      internals.H = before;
      for (const run of effects) run();
      if (!again) return drawn;
    }
    throw new Error("the component never settles");
  };
}

/** Laps driven and fuel burnt, with restarts, refuels and laps that count up by more than one */
function fuelUseDrive(): number[] {
  const provider = mounted(HudRunProvider);
  const out: number[] = [];
  let runId = 0;
  let lapCount = Math.floor(within(0, 3));
  let fuelKg = within(2, 40);
  const burn = chance(0.1) ? 0 : within(0, 0.3);
  const steps = Math.floor(within(50, 400));
  for (let k = 0; k < steps; k++) {
    fuelKg = Math.max(0, fuelKg - burn * within(0.5, 1.5));
    if (chance(0.1)) lapCount++;
    if (chance(0.005)) lapCount += chance(0.5) ? 1 : -1;
    if (chance(0.01)) fuelKg += within(0, 20);
    if (chance(0.01)) fuelKg += within(0.4, 0.6);
    if (chance(0.01)) runId++;
    const t = { runId, lapCount, fuelKg: Math.round(fuelKg * 100) / 100, sectorTimesMs: [0, 0, 0], lastLapTimeMs: null } as unknown as CarTelemetry;
    const drawn = provider({ t, children: null }) as React.ReactElement<{ value: { fuelPerLapKg: number | null } }>;
    out.push(drawn.props.value.fuelPerLapKg ?? NONE);
  }
  return out;
}

// The provider's own clock, which nothing here reads
(globalThis as unknown as Record<string, unknown>).window = { setInterval: () => 0, clearInterval: () => undefined };

printFingerprints("hud-notices-reference.ts", COUNT, {
  goingWrongWay: (i) => {
    const distDeltaM = chance(0.1) ? undefined : chance(0.3) ? inputAt(i) : around(-5, 5);
    const onRoad = chance(0.8);
    return goingWrongWay({ distDeltaM, onRoad, speedMs: around(4, 7) }) ? 1 : 0;
  },
  fuelLaps: (i) => {
    const fuelKg = chance(0.2) ? inputAt(i) : around(0, 5);
    const perLapKg = chance(0.1) ? null : chance(0.2) ? around(-0.02, 0.03) : around(0, 4);
    const laps = fuelLapsOnBoard(fuelKg, perLapKg);
    return [laps ?? NONE, levelOf(lowFuelLevel(laps)), levelOf(lowFuelLevel(chance(0.2) ? 0.5 * Math.floor(within(0, 5)) : around(0, 2)))];
  },
  // A drive is long: one on every 100th call
  wrongWayWatch: (i) => (i % 100 === 0 ? wrongWayDrive() : []),
  lowFuelWatch: (i) => (i % 100 === 0 ? lowFuelDrive() : []),
  fuelUse: (i) => (i % 100 === 0 ? fuelUseDrive() : []),
});
