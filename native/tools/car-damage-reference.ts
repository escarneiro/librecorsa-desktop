/**
 * What the web's `car-damage.ts` makes of made-up hits, for tests/car_damage_test.cpp: what each breaks, what that costs
 * the car, what the HUD is told of it (`player-damage.ts`), its alerts and its words (`damage-words.ts`).
 *
 * In a checkout of upstream's main with this folder copied into it, from the repository's root:
 *   npx tsx native/tools/car-damage-reference.ts > native/tests/car_damage_reference.json
 */
import { CarDamage, createDamageAlertTracker, detectDamageAlert } from "../../src/lib/sim/car-damage";
import { damageStatusOf, PLAYER_HALF_LENGTH_M, PLAYER_HALF_WIDTH_M } from "../../src/lib/sim/player-damage";
import { formatDamageAlert, worstPart } from "../../src/components/hud/damage-words";

let seed = 80513;
const random = () => {
  // mulberry32
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const within = (lo: number, hi: number) => lo + (hi - lo) * random();
const pick = <T,>(of: readonly T[]): T => of[Math.floor(random() * of.length)];

/** Where a zone or a wheel begins, and speeds where something starts to break: on it and just beside it */
const nearly = (v: number) => v + pick([0, 0, 1e-9, -1e-9, 0.01, -0.01]);

const cars = Array.from({ length: 260 }, (_, k) => {
  const level = pick(["off", "reduced", "reduced", "full", "full", "full", "full"] as const);
  const chances: number[] = [];
  const size = k % 3 === 0 ? [2.5, 0.975] : [PLAYER_HALF_LENGTH_M, PLAYER_HALF_WIDTH_M];
  const damage = new CarDamage(level, size[0], size[1], () => {
    const c = pick([random(), random(), 0.6, 0.5999999]);
    chances.push(c);
    return c;
  });
  const tracker = createDamageAlertTracker();
  const seen = () => {
    const s = damageStatusOf(damage);
    return s ? [s.front, s.rear, s.left, s.right, ...s.suspension, ...s.punctured.map(Number), s.overall, Number(s.terminal), s.steerPull ?? ""] : null;
  };
  // Some are first looked at when already broken
  const lookedAt = k % 5 === 0 ? 2 : 0;
  let nowMs = 1000;
  // Soft knocks for one car, hard ones for another
  const most = pick([5, 9, 14, 20, 30]);
  const steps = Array.from({ length: 12 }, (_, i) => {
    nowMs += pick([100, 800, 2499, 2500, 6000]);
    const repaired = random() < 0.06;
    if (repaired) damage.reset();
    const speed = random() < 0.25 ? nearly(pick([2, 4, 8, 6.5, 24, 34, 4.8, 3.2])) : within(0, most);
    const x = random() < 0.2 ? nearly(pick([-1, 1]) * pick([0.45, 1, 0]) * size[1]) : within(-1.2, 1.2) * size[1];
    const z = random() < 0.2 ? nearly(pick([-1, 1]) * pick([0.45, 1 / 1.4, 0]) * size[0]) : within(-1.1, 1.1) * size[0];
    const wall = random() < 0.7;
    const report = damage.registerImpact({ localX: x, localZ: z, speedMs: speed, source: wall ? "wall" : "car" });
    const e = damage.effects();
    const status = damageStatusOf(damage);
    const alert = i >= lookedAt ? detectDamageAlert(status, nowMs, tracker) : null;
    return {
      hit: [x, z, speed, Number(wall)],
      ...(repaired ? { repaired } : {}),
      new: damage.pristine,
      report: report && [report.severity, report.zone, Number(report.puncture), Number(report.terminal)],
      effects: [e.frontDownforceMult, e.rearDownforceMult, e.dragMult, ...e.wheelGripMult, ...e.wheelToeRad.map((t) => t + 0), e.powerMult],
      seen: seen(),
      ...(i >= lookedAt ? { ms: nowMs } : {}),
      ...(alert
        ? { alert: { kind: alert.kind, critical: alert.severity === "critical", corner: alert.corner ?? "", pull: alert.pull ?? "", words: [formatDamageAlert(alert, "openWheel"), formatDamageAlert(alert, "road")] } }
        : {}),
      ...(status ? { worst: [worstPart(status, "openWheel"), worstPart(status, "gt3")] } : {}),
    };
  });
  return { level, size, chances, steps };
});
const kinds = new Map<string, number>();
for (const c of cars) for (const s of c.steps) if (s.alert) kinds.set(s.alert.kind, (kinds.get(s.alert.kind) ?? 0) + 1);
console.error([...kinds].map(([a, b]) => `${a} ${b}`).join(", "));
process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/car-damage-reference.ts", cars })}\n`);
