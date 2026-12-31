/**
 * What the web version's replay keeps and plays: made-up runs of cars that come and go, recorded, looked at, cut off
 * and recorded on (`ReplayBuffer`), the moments noticed in them (`ReplayMomentWatch`)
 * what is said of the car that is followed (`replayCarView`, `inputTrace`) and the highlights, as fingerprints for
 * `tests/replay_test.cpp`. From the repository's root:
 *
 *   npx tsx native/tools/replay-reference.ts > native/tests/replay_reference.inc
 */
import { ReplayBuffer, type ReplayEvent } from "../../src/lib/sim/replay-buffer";
import { ReplayMomentWatch, nearestCarId } from "../../src/lib/sim/replay-record";
import { findHighlights, highlightWindows, nextReelIndex, type ReplayHighlight } from "../../src/lib/sim/replay-highlights";
import { REPLAY_TRACE_MAX, REPLAY_TRACE_S, replayCarView } from "../../src/lib/sim/replay-view";
import type { ReplayCarState } from "../../src/lib/sim/lap-types";
import type { PlayerDamageStatus } from "../../src/types/f1";
import { printFingerprints, within } from "./fingerprint";

const chance = (share: number) => within(0, 1) < share;
const pick = (n: number) => Math.floor(within(0, n));
const idOf = (n: number) => (n === 0 ? "player" : `car-${String(n).padStart(3, "0")}`);
const numberOf = (id: string | undefined) => (id === undefined ? -1 : id === "player" ? 0 : Number(id.slice(4)));
const KINDS = ["contact", "wall", "best"];

function made(n: number): ReplayCarState {
  const c: ReplayCarState = {
    id: idOf(n), x: within(-900, 900), y: within(-20, 20), z: within(-900, 900),
    qx: within(-1, 1), qy: within(-1, 1), qz: within(-1, 1), qw: within(-1, 1),
    speedKmh: within(0, 300), steer: within(-1, 1), throttle: within(0, 1), brake: within(0, 1), gear: pick(9) - 1, rpm: within(0, 9000),
  };
  if (chance(0.9)) c.s = chance(0.2) ? within(0, 10) : chance(0.2) ? within(4990, 5000) : within(0, 900);
  if (chance(0.9)) c.lap = pick(9);
  if (chance(0.1)) c.outLap = true;
  if (chance(0.7)) c.distM = within(0, 20000);
  if (chance(0.2)) c.pit = true;
  if (chance(0.2)) c.offTrack = true;
  return c;
}

/** Turned a little, a little further on: what follows a moment in a real run */
function moved(c: ReplayCarState): ReplayCarState {
  const d: ReplayCarState = { ...c };
  d.x += within(-4, 4); d.y += within(-0.1, 0.1); d.z += within(-4, 4);
  d.qx += within(-0.02, 0.02); d.qy += within(-0.02, 0.02); d.qz += within(-0.02, 0.02); d.qw += within(-0.02, 0.02);
  if (chance(0.1)) { d.qx = -d.qx; d.qy = -d.qy; d.qz = -d.qz; d.qw = -d.qw; }
  d.speedKmh += within(-2, 2);
  if (d.s !== undefined) d.s += within(0, 4);
  if (d.lap !== undefined && chance(0.02)) d.lap += 1;
  if (chance(0.05)) d.pit = d.pit ? undefined : true;
  return d;
}

const damaged = (): PlayerDamageStatus | undefined =>
  chance(0.3)
    ? undefined
    : ({ front: pick(3) / 4, rear: 0, left: 0, right: 0, overall: pick(2), terminal: chance(0.3), steerPull: "none", suspension: [0, 0, 0, pick(2)], punctured: [chance(0.5), false, false, false] } as unknown as PlayerDamageStatus);

const eventNumbers = (events: readonly ReplayEvent[]) => [events.length, ...events.flatMap((e) => [e.tS, KINDS.indexOf(e.kind), numberOf(e.a), numberOf(e.b), e.value])];

function looked(b: ReplayBuffer, last: number): number[] {
  const out = [b.frameCount, b.startS, b.endS, b.durationS, b.windowFull ? 1 : 0, b.byteLength];
  const ids = b.carIds();
  out.push(ids.length, ...ids.map(numberOf));
  for (const m of b.lapMarkers()) out.push(m.lap, m.timeS);
  out.push(...eventNumbers(b.events()));
  for (let k = 0; k < 6; k++) {
    const t = k === 0 ? NaN : k === 1 && b.frameCount > 0 ? b.timeAt(pick(b.frameCount)) : within(-1, last + 1);
    const frame = b.frameAt(t);
    for (const c of frame?.cars ?? []) {
      out.push(numberOf(c.id), c.x, c.y, c.z, c.qx, c.qy, c.qz, c.qw, c.speedKmh, c.steer, c.throttle, c.brake, c.gear, c.rpm);
      out.push(c.s ?? -1, c.lap ?? -1, c.outLap ? 1 : 0, c.distM ?? -1, c.pit ? 1 : 0, c.offTrack ? 1 : 0);
    }
    const v = b.velocityAt(t, idOf(pick(6)));
    out.push(v.x, v.y, v.z);
    const d = b.playerDamageAt(t);
    out.push(d ? d.front : -1, d ? d.overall : -1, d?.terminal ? 1 : 0, d ? d.suspension[3] : -1, d?.punctured[0] ? 1 : 0);
  }
  return out;
}

function recording(i: number): number[] {
  const hz = chance(0.5) ? 20 : 4;
  const b = new ReplayBuffer({ maxSeconds: chance(0.3) ? within(2, 20) : within(20, 200), hz, maxCars: 2 + pick(6) });
  const out: number[] = [];
  let t = within(0, 3);
  let next = 1;
  let cars = [made(0)];
  const rounds = 1 + pick(4);
  for (let r = 0; r < rounds; r++) {
    const n = pick(i % 10 === 0 ? 1500 : 200);
    for (let k = 0; k < n; k++) {
      if (chance(0.03)) cars.push(made(next++));
      if (cars.length > 0 && chance(0.03)) cars.splice(pick(cars.length), 1);
      if (chance(0.01) && !cars.some((c) => c.id === "player")) cars.unshift(made(0));
      cars = cars.map(moved);
      b.push(t, cars);
      if (chance(0.05)) b.pushPlayerDamage(t, damaged());
      if (chance(0.1)) b.pushEvent(t, KINDS[pick(3)] as ReplayEvent["kind"], idOf(pick(4)), chance(0.6) ? idOf(pick(4)) : undefined, within(0, 20));
      t += chance(0.05) ? within(0, 0.3) : 1 / hz;
      if (chance(0.01)) t -= within(0, 0.2);
    }
    out.push(...looked(b, t));
    if (chance(0.5)) {
      b.truncateAfter(chance(0.05) ? -5 : chance(0.05) ? NaN : within(b.startS || 0, t + 0.1));
      t = Number.isNaN(b.endS) ? t : b.endS + 1 / hz;
      out.push(...looked(b, t));
    } else if (chance(0.1)) {
      b.clear();
      out.push(...looked(b, t));
    }
  }
  return out;
}

/** As drive-session.ts does at each recording, but for the names */
function moments(): number[] {
  const b = new ReplayBuffer({ maxSeconds: 1000, hz: 20 });
  const watch = new ReplayMomentWatch();
  const count = 2 + pick(5);
  let contacts = pick(2);
  let walls = pick(2);
  const bests: (number | null)[] = Array.from({ length: count }, () => null);
  let t = 0;
  const n = 20 + pick(100);
  for (let k = 0; k < n; k++) {
    for (let step = 0; step < 3; step++) if (chance(0.1)) watch.noteTouch(idOf(1 + pick(count)));
    const cars = Array.from({ length: count }, (_, c) => ({ ...made(c), x: within(0, 12), z: within(0, 12) }));
    if (chance(0.1)) contacts++;
    if (chance(0.1)) walls++;
    const contactSpeed = within(0, 9);
    const wallSpeed = within(0, 9);
    for (let c = 0; c < count; c++) if (chance(0.05)) bests[c] = chance(0.1) ? 0 : within(60000, 90000);
    b.push(t, cars);
    for (let c = 1; c < count; c++) if (watch.bestLap(idOf(c), bests[c])) b.pushEvent(t, "best", idOf(c), undefined, bests[c] ?? 0);
    watch.flushTouches(cars, count, b, t);
    if (watch.playerContact(contacts)) b.pushEvent(t, "contact", "player", nearestCarId(cars, count, cars[0]), contactSpeed);
    if (watch.wallHit(walls, wallSpeed)) b.pushEvent(t, "wall", "player", undefined, wallSpeed);
    if (watch.bestLap("player", bests[0])) b.pushEvent(t, "best", "player", undefined, bests[0] ?? 0);
    if (chance(0.01)) watch.reset();
    t += chance(0.1) ? 1.5 : 0.05;
  }
  return eventNumbers(b.events());
}

/** One of the cars followed, at chosen times of a run in which it comes and goes */
function followed(): number[] {
  const b = new ReplayBuffer({ maxSeconds: chance(0.5) ? 6 : 1000, hz: 20 });
  const out: number[] = [];
  let cars = [made(0), made(1), made(2), made(3)];
  let t = within(0, 3);
  const n = 1 + pick(200);
  for (let k = 0; k < n; k++) {
    cars = cars.map(moved);
    for (const c of cars) c.throttle = within(-0.2, 1.2);
    b.push(t, cars.filter(() => chance(0.95)));
    t += chance(0.05) ? within(0, 1) : 0.05;
  }
  for (let k = 0; k < 8; k++) {
    const at = k === 0 ? NaN : k === 1 ? b.startS : k === 2 ? b.endS : within(-1, t + 1);
    const id = idOf(pick(5));
    const most = chance(0.3) ? 1 + pick(20) : REPLAY_TRACE_MAX;
    const trace = new Float32Array(most * 4);
    const count = b.inputTrace(id, at, chance(0.3) ? within(0, 3) : REPLAY_TRACE_S, trace);
    out.push(count, ...trace.subarray(0, count * 4));
    const frame = { t: at, cars: (b.frameAt(at)?.cars ?? []).map((c) => ({ ...c })) };
    for (const c of frame.cars) {
      if (chance(0.1)) c.speedKmh = chance(0.5) ? NaN : -3;
      if (chance(0.1)) c.rpm = chance(0.5) ? Infinity : -3;
      if (chance(0.1)) c.throttle = NaN;
      if (chance(0.1)) c.brake = within(-1, 2);
      if (chance(0.1)) c.steer = chance(0.3) ? NaN : within(-2, 2);
    }
    const v = replayCarView(frame, id, trace, count);
    out.push(v ? 1 : 0);
    if (v) out.push(v.speedKmh, v.gear ?? 0, v.rpm ?? 0, v.throttle, v.brake, v.steer, v.position ?? -1, v.of, v.pit ? 1 : 0, v.offTrack ? 1 : 0);
  }
  return out;
}

const HIGHLIGHTS: ReplayHighlight["kind"][] = ["contact", "wall", "overtake", "offTrack", "slide", "fastestLap"];

/** Cars that drive close together, slide, leave the road and pass one another */
function highlights(): number[] {
  const hz = chance(0.7) ? 20 : 3;
  const b = new ReplayBuffer({ maxSeconds: chance(0.3) ? within(5, 40) : 1000, hz });
  const cars = Array.from({ length: 1 + pick(6) }, (_, i) => ({
    id: idOf(i), heading: within(-3, 3), speed: within(5, 60), slip: 0, x: within(-50, 50), z: within(-50, 50), dist: within(0, 30), pit: false, off: false,
  }));
  let t = within(0, 3);
  const n = pick(1500);
  for (let k = 0; k < n; k++) {
    const now: ReplayCarState[] = [];
    for (const c of cars) {
      c.heading += within(-0.05, 0.05);
      c.speed += within(-1, 1);
      if (chance(0.02)) c.slip = chance(0.6) ? 0 : within(-1, 1);
      if (chance(0.003)) c.pit = !c.pit;
      if (chance(0.02)) c.off = !c.off;
      c.x += (Math.sin(c.heading + c.slip) * c.speed) / hz;
      c.z += (Math.cos(c.heading + c.slip) * c.speed) / hz;
      c.dist += c.speed / hz + within(-0.5, 0.5);
      if (chance(0.001)) c.dist += 100;
      const car: ReplayCarState = { id: c.id, x: c.x, y: 0, z: c.z, qx: 0, qy: Math.sin(c.heading / 2), qz: 0, qw: Math.cos(c.heading / 2), speedKmh: c.speed * 3.6, steer: 0, throttle: 0, brake: 0, gear: 1, rpm: 0 };
      if (chance(0.998)) car.distM = c.dist;
      if (c.pit) car.pit = true;
      if (c.off) car.offTrack = true;
      if (chance(0.999)) now.push(car);
    }
    b.push(t, now);
    if (chance(0.005)) b.pushEvent(t, KINDS[pick(3)] as ReplayEvent["kind"], idOf(pick(4)), chance(0.6) ? idOf(pick(4)) : undefined, within(-1, 20));
    t += chance(0.002) ? within(0, 3) : 1 / hz;
  }
  const out: number[] = [];
  for (const most of [30, 5, pick(3)]) {
    const list = findHighlights(b, most);
    out.push(list.length, ...list.flatMap((h) => [h.tS, HIGHLIGHTS.indexOf(h.kind), numberOf(h.carId), numberOf(h.otherId), h.score]));
    const windows = highlightWindows(list, b.startS, b.endS);
    out.push(...windows.flatMap((w) => [w.fromS, w.toS]));
    for (let i = nextReelIndex(windows, 0); i >= 0; i = nextReelIndex(windows, i + 1)) out.push(i);
  }
  return out;
}

printFingerprints("replay-reference.ts", 300, { recording, moments, followed, highlights });
