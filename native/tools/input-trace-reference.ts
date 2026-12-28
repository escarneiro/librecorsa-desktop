/**
 * What the web's input trace draws of made-up pedals and steering, for tests/input_trace_test.cpp (hud/input_trace): the
 * component itself (`InputTrace.tsx`) run without a page, onto a canvas that writes down each line. From the
 * repository's root:
 *
 *   npx tsx native/tools/input-trace-reference.ts > native/tests/input_trace_reference.inc
 */
import { readFileSync } from "node:fs";
import path from "node:path";
import { transformSync } from "esbuild";
import { printFingerprints, within } from "./fingerprint";

type Sample = Record<string, number | boolean | undefined>;

const text = readFileSync(path.join(__dirname, "../../src/components/hud/InputTrace.tsx"), "utf8");
const body = text.slice(text.indexOf("/** Canvas size"));
const source = `${transformSync(body.replace(/^export /gm, ""), { loader: "tsx", jsxFactory: "h", jsxFragment: "h" }).code}\nreturn InputTrace;`;

let clock = 0;
let frame: (() => void) | null = null;
/** What the last frame drew: each line's ink, dash, opacity and places, then the clip marks */
let drawn: number[] = [];

const INKS = ["throttle", "brake", "info", "caution", "loss"];
const state = { alpha: 1, dash: 0 };
const stack: (typeof state)[] = [];
let line: number[] = [];
const canvas2d = {
  strokeStyle: "",
  fillStyle: "",
  lineWidth: 0,
  lineJoin: "",
  set globalAlpha(v: number) { state.alpha = v; },
  setLineDash: (d: number[]) => { state.dash = d.length; },
  save: () => stack.push({ ...state }),
  restore: () => Object.assign(state, stack.pop()),
  setTransform: () => {},
  clearRect: () => {},
  beginPath: () => { line = []; },
  moveTo: (x: number, y: number) => line.push(x, y),
  lineTo: (x: number, y: number) => line.push(x, y),
  stroke() {
    const ink = INKS.indexOf(this.strokeStyle);
    // The guides behind them have no ink of the palette
    if (ink >= 0) drawn.push(ink, state.dash > 0 ? 1 : 0, state.alpha, line.length / 2, ...line);
  },
  fillRect(x: number, _y: number, w: number) {
    if (this.fillStyle === "loss") drawn.push(x, w);
  },
};
const canvas = { width: 0, height: 0, getContext: () => canvas2d };

/** One trace: its hooks in order, rendered with each sample */
function trace(width: number) {
  const slots: { value?: unknown; deps?: unknown[] }[] = [];
  let at = 0;
  const effects: (() => void)[] = [];
  const same = (a?: unknown[], b?: unknown[]) => a !== undefined && b !== undefined && a.every((v, i) => Object.is(v, b[i]));
  const slot = () => (slots[at] ??= {}, slots[at++]);
  let refs = 0;
  const useMemo = (make: () => unknown, deps: unknown[]) => {
    const s = slot();
    if (!same(s.deps, deps)) (s.value = make()), (s.deps = deps);
    return s.value;
  };
  const tx = (key: string) => key;
  const world: Record<string, unknown> = {
    useRef: (first: unknown) => (slot().value ??= { current: refs++ === 0 ? canvas : first }, slots[at - 1].value),
    useMemo,
    useCallback: (f: unknown, deps: unknown[]) => useMemo(() => f, deps),
    useEffect: (run: () => void, deps: unknown[]) => {
      const s = slot();
      if (same(s.deps, deps)) return;
      s.deps = deps;
      effects.push(run);
    },
    useHudSkin: () => null,
    useHudModeRef: () => useMemo(() => ({ current: "full" }), []),
    useTranslations: () => tx,
    tokenColor: (name: string) => name,
    performance: { now: () => clock },
    window: { devicePixelRatio: 1 },
    requestAnimationFrame: (f: () => void) => (frame = f, 1),
    cancelAnimationFrame: () => {},
    h: () => null,
    skinCss: {},
    SkinPanel: "p", HUD_BRAKE: "", HUD_GLASS: "", HUD_INFO: "", HUD_LBL: "", HUD_THROTTLE: "",
  };
  const Component = new Function(...Object.keys(world), source)(...Object.values(world)) as (p: unknown) => unknown;
  return (sample: Sample) => {
    at = 0;
    Component({ sample, width, aside: "pedals", frameless: true });
    effects.splice(0).forEach((run) => run());
  };
}

const chance = (share: number) => within(0, 1) < share;
const kept = (last: number, lo: number, hi: number) => (chance(0.5) ? last : chance(0.3) ? lo + Math.floor(within(0, 3)) * (hi - lo) / 2 : within(lo - 0.1, hi + 0.1));
let show: (s: Sample) => void;
let throttle = 0, brake = 0, steering = 0;
let quiet = false;

printFingerprints("input-trace-reference.ts", 4000, {
  // A trace over made-up drives: every 200th picture a new one, now and then a stretch in which nothing changes
  trace: (i) => {
    if (i % 200 === 0) {
      clock = within(0, 1e6);
      throttle = brake = steering = 0;
      show = trace(216);
    }
    clock += chance(0.01) ? within(0, 7000) : within(1, 40);
    if (chance(0.05)) quiet = !quiet;
    if (!quiet) {
      throttle = kept(throttle, 0, 1);
      brake = kept(brake, 0, 1);
      steering = kept(steering, -1, 1);
    }
    const cutT = chance(0.02) ? within(0, 0.05) : 0;
    const cutB = chance(0.02) ? within(0, 0.05) : 0;
    const input = chance(0.3) ? undefined : chance(0.9) ? steering : steering + within(-0.03, 0.03);
    const ffbClip = chance(0.1);
    show({ throttle, brake, steering, steerInput: input, throttleOut: throttle - cutT, brakeOut: brake - cutB, ffbClip });
    clock += within(0, 10);
    drawn = [];
    frame!();
    return drawn;
  },
});
