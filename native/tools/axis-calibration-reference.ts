/**
 * What the web's calibrator makes of a wheel and pedals moved about, for tests/axis_calibration_test.cpp
 * (input/axis_calibration): the component itself (`AxisCalibrator` in WheelStep.tsx, which it keeps to itself: taken
 * from its source) run without a page, frame by frame, with its stage, its meter and what it reports. From the
 * repository's root:
 *
 *   npx tsx native/tools/axis-calibration-reference.ts > native/tests/axis_calibration_reference.json
 */
import { readFileSync } from "node:fs";
import path from "node:path";
import { transformSync } from "esbuild";
import * as input from "../../src/lib/input/device-input";

// mulberry32
let seed = 20261227;
const random = () => {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const chance = (p: number) => random() < p;
const within = (lo: number, hi: number) => lo + (hi - lo) * random();
const pick = <T,>(list: readonly T[]) => list[Math.floor(random() * list.length)];
const round = (v: number) => Math.round(v * 1e4) / 1e4;

const file = path.join(__dirname, "../../src/components/menu/steps/WheelStep.tsx");
const text = readFileSync(file, "utf8");
const from = text.indexOf("const AxisCalibrator: React.FC");
const to = text.indexOf("\n};\n", from) + 4;
const detect = /^const STEER_DETECT = .*$/m.exec(text)?.[0];
if (from < 0 || to < 4 || !detect) throw new Error("AxisCalibrator isn't where it was in WheelStep.tsx");
const source = `${transformSync(`${detect}\n${text.slice(from, to)}`, { loader: "tsx", jsxFactory: "h" }).code}\nreturn AxisCalibrator;`;

interface Pad { id: string; mapping: string; axes: number[]; buttons: never[] }
type Binding = { padId: string; axis: number; center?: number; invert?: boolean; idle?: number; full?: number };
type Element = { type: unknown; props: Record<string, unknown>; children: unknown[] };

let pads: Pad[] = [];
let frames: ((t: number) => void)[] = [];
const world = {
  requestAnimationFrame: (run: (t: number) => void) => frames.push(run),
  cancelAnimationFrame: () => (frames = []),
  window: { addEventListener: () => {}, removeEventListener: () => {} },
  suspendMenuNav: () => () => {},
  padPressTracker: () => () => false,
  connectedPads: () => pads,
  useTranslations: () => (key: string) => key,
  Button: "button",
  h: (type: unknown, props: Record<string, unknown> | null, ...children: unknown[]): Element => ({ type, props: props ?? {}, children: children.flat() }),
};

/** One calibration on the page: the component's hooks in order, rendered again after each change */
function calibrator(props: Record<string, unknown>) {
  const slots: { value?: unknown; deps?: unknown[]; end?: () => void }[] = [];
  let at = 0;
  let dirty = false;
  const slot = () => (slots[at] ??= {}, slots[at++]);
  const same = (a?: unknown[], b?: unknown[]) => a !== undefined && b !== undefined && a.every((v, i) => Object.is(v, b[i]));
  const effects: (() => void)[] = [];
  const hooks = {
    useState: (first: unknown) => {
      const s = slot();
      if (!("value" in s)) s.value = first;
      return [s.value, (next: unknown) => ((dirty ||= !Object.is(next, s.value)), (s.value = next))];
    },
    useRef: (first: unknown) => (slot().value ??= { current: first }, slots[at - 1].value),
    useMemo: (make: () => unknown, deps: unknown[]) => {
      const s = slot();
      if (!same(s.deps, deps)) (s.value = make()), (s.deps = deps);
      return s.value;
    },
    useEffect: (run: () => (() => void) | undefined, deps: unknown[]) => {
      const s = slot();
      if (same(s.deps, deps)) return;
      s.deps = deps;
      effects.push(() => (s.end?.(), (s.end = run() ?? undefined)));
    },
  };
  const all = { ...input, ...world, ...hooks };
  const names = Object.keys(all).filter((n) => /^[A-Za-z_$][\w$]*$/.test(n) && n !== "default");
  const Component = new Function(...names, source)(...names.map((n) => (all as Record<string, unknown>)[n])) as (p: unknown) => Element;
  let shown: Element;
  const render = () => {
    do {
      at = 0;
      dirty = false;
      shown = Component(props);
      effects.splice(0).forEach((run) => run());
    } while (dirty);
  };
  render();
  const button = (label: string) => {
    const find = (e: unknown): Element | null => {
      if (!e || typeof e !== "object") return null;
      const el = e as Element;
      if (el.type === "button" && el.children.includes(label)) return el;
      return (el.children ?? []).map(find).find(Boolean) ?? null;
    };
    return find(shown);
  };
  return {
    press(label: string) {
      const b = button(label);
      if (b) (b.props.onClick as () => void)(), dirty && render();
      return b !== null;
    },
    frame(t: number) {
      frames.splice(0).forEach((run) => run(t));
      if (dirty) render();
    },
    stage: () => slots[0].value as string,
    meter: () => slots[1].value as number,
    end: () => slots.forEach((s) => s.end?.()),
  };
}

const NAMES = ["Wheel (Vendor: 046d Product: c24f)", "Pedals (Vendor: 0eb7 Product: 0001)", "vJoy Device (Vendor: 1234 Product: bead)"];
const KEYS = ["046d:c24f", "0eb7:0001", "1234:bead"];
const TARGETS = ["steer", "throttle", "brake", "clutch", "handbrake"] as const;

const runs = Array.from({ length: 160 }, () => {
  const target = chance(0.35) ? "steer" : pick(TARGETS);
  const devices = [0, 1, 2].filter((i) => i === 0 || chance(0.6));
  const rests = devices.map(() => Array.from({ length: 3 }, () => round(pick([0, 1, -1, within(-1, 1), within(-0.1, 0.1)]))));
  // The one made-up device copies the wheel, a little behind or ahead of it
  const copies = devices.includes(2) && chance(0.7);
  if (copies) rests[devices.indexOf(2)] = [...rests[0]];
  const exclude = Array.from({ length: Math.floor(within(0, 3)) }, () => ({ device: pick(devices), axis: Math.floor(within(0, 3)) }));
  // Which axis goes where: a press or a turn, sometimes a small one, and what else stirs
  const mover = { device: Math.floor(within(0, devices.length)), axis: Math.floor(within(0, 3)) };
  const way = pick([2, 1.6, 0.9, 0.3, 0.26, 0.2, 0.15, 0.1, 0.05]) * pick([1, -1]) * within(0.9, 1.1);
  const press = { from: within(1, 8), to: within(10, 22), back: within(24, 45), left: within(0, 0.3) };
  const stir = chance(0.4) ? { device: Math.floor(within(0, devices.length)), axis: Math.floor(within(0, 3)), way: within(-0.3, 0.3) } : null;
  const noise = pick([0, 0.002, 0.02]);
  const saves = chance(0.4) ? Math.floor(within(12, 50)) : -1;

  let result: Binding | null = null;
  const take = (b: Binding) => void (result ??= b);
  pads = devices.map((d, i) => ({ id: NAMES[d], mapping: "", axes: [...rests[i]], buttons: [] }));
  frames = [];
  const web = calibrator({
    target,
    exclude: exclude.map((e) => ({ padId: NAMES[e.device], axis: e.axis })),
    onSteer: take,
    onPedal: (_: string, b: Binding) => take(b),
    onCancel: () => {},
  });
  web.press("continue");
  let t = round(within(1000, 5000));
  const out = [];
  for (let i = 1; i < 55 && !result; i++) {
    t = round(t + within(10, 40));
    const share = i < press.from ? 0 : i < press.to ? (i - press.from) / (press.to - press.from) : i < press.back ? 1 : Math.max(press.left, 1 - (i - press.back) / 6);
    pads = devices.map((d, k) => ({
      id: NAMES[d],
      mapping: "",
      buttons: [],
      axes: rests[k].map((rest, axis) => {
        const own = mover.device === k && mover.axis === axis;
        const copied = copies && d === 2 && mover.device === 0 && mover.axis === axis;
        let v = rest + (own ? way * share : copied ? way * share * 1.05 : 0) + within(-noise, noise);
        if (stir && stir.device === k && stir.axis === axis) v += stir.way * Math.sin(i / 5);
        return round(Math.max(-1, Math.min(1, v)));
      }),
    }));
    web.frame(t);
    const meter = web.meter();
    const stage = web.stage();
    if (i === saves && !result) web.press("save");
    out.push({ t, axes: pads.map((p) => p.axes), stage, meter, save: i === saves });
  }
  web.end();
  const r = result as Binding | null;
  return {
    target,
    devices: devices.map((d, i) => ({ key: KEYS[d], name: NAMES[d], rests: rests[i] })),
    exclude: exclude.map((e) => ({ key: KEYS[e.device], axis: e.axis })),
    frames: out,
    result: r && { ...r, padId: undefined, key: KEYS[NAMES.indexOf(r.padId)] },
  };
});
console.log(JSON.stringify({ tool: "axis-calibration-reference.ts", runs }));
