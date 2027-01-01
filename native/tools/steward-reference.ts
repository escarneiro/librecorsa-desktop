/**
 * Made-up incidents judged by the web version's own race control (`RaceSteward` as a room's host runs it, and the
 * yellow flags of `mp-flags.ts`), for tests/steward_test.cpp: cars that run into each other, cut across, brake for
 * nothing, weave, spin, stand on the road, drive the wrong way, hold up who laps them. Their packets come late, on
 * clocks of their own. In a checkout of upstream with this folder copied into it, from the repository's root:
 *
 *   npx tsx native/tools/steward-reference.ts > native/tests/steward_reference.json
 *
 * WIDE=1 makes many more (LCD_STEWARD_REFERENCE=FILE).
 */
import { RaceSteward } from "../../src/lib/net/steward/race-steward";
import { MultiplayerFlags, type FlagCar } from "../../src/lib/sim/mp-flags";

const random = (seed: number) => {
  let a = seed >>> 0;
  return () => {
    a = (a + 0x6d2b79f5) >>> 0;
    let t = a;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
};
const to = (digits: number) => (x: number) => Math.round(x * digits) / digits || 0;
const fine = to(1e4);
const rough = to(100);

const wide = process.env.WIDE === "1";
const RACE = "race7";
const MODES = ["cruise", "chase", "brake", "swerve", "weave", "spin", "park", "wrong", "pit", "off", "hold"] as const;
type Mode = (typeof MODES)[number];

interface Car {
  id: string;
  z: number;
  x: number;
  v: number;
  vx: number;
  yaw: number;
  turn: number;
  brake: number;
  throttle: number;
  mode: Mode;
  until: number;
  target: number;
  closing: number;
  lane: number;
  laps: number;
  clock: number;
  trip: number;
  side: number;
  gone: boolean;
}

const games: unknown[] = [];
// Those that have a bit of everything
const KEPT = [1, 4, 6, 15, 38, 47, 72, 80, 117, 379];
for (const n of wide ? Array.from({ length: 400 }, (_, i) => i) : KEPT) {
  const dice = random(41_000 + n * 7919);
  const from = (a: number, b: number) => a + (b - a) * dice();
  const chance = (p: number) => dice() < p;
  const pick = <T,>(of: readonly T[]): T => of[Math.floor(dice() * of.length)];
  const lap = Math.round(from(900, 7000));
  const count = 2 + Math.floor(dice() * 4);
  const startsAt = 100_000;
  const truce = chance(0.2);
  const noTouches = chance(0.06);
  const ids = Array.from({ length: count }, (_, i) => `p${i}`);
  const exempt = chance(0.3) ? [pick(ids)] : [];
  const steward = new RaceSteward(
    RACE,
    ids,
    { enforce: true, judgeContact: true, autoModeration: true, blueFlags: true, lapLengthM: lap, ghostOpeningLap: truce, ghostAll: noTouches },
    startsAt,
  );
  steward.setExempt(exempt);
  const begins = chance(0.3) ? 0 : from(30, 90);
  const ahead = chance(0.7) ? lap * 1.2 : 100;
  const cars: Car[] = ids.map((id, i) => ({
    id, z: ahead + 300 - i * from(7, 14), x: i % 2 ? 1.8 : -1.8, v: begins === 0 ? 0 : 45, vx: 0, yaw: 0, turn: 0, brake: 0, throttle: 1,
    mode: "cruise", until: from(1, 6), target: 0, closing: 5, lane: i % 2 ? 1.8 : -1.8, laps: i > 0 && chance(0.35) ? 1 : 0,
    clock: Math.round(from(-9000, 9000)), trip: from(10, 90), side: 1, gone: false,
  }));
  const steps: unknown[] = [];
  const recent = new Map<string, number>();
  const pace = from(38, 62);
  const dt = 0.1;
  // One that does nothing but one thing, for the judges that take long to speak
  const habit: Mode | null = chance(0.45) ? pick(["park", "wrong", "weave", "hold", "chase", "swerve"] as const) : null;
  const total = 90;
  for (let k = 0; k < total / dt; k++) {
    const t = begins + k * dt;
    const said: unknown[] = [];
    for (const [i, car] of cars.entries()) {
      // What it does next
      if (t > begins + car.until) {
        const next: Mode = i === 0 && habit && chance(0.7) ? habit : chance(0.45) ? "cruise" : pick(MODES);
        car.mode = next;
        car.target = Math.floor(dice() * count);
        if (car.target === i) car.target = (i + 1) % count;
        car.closing = from(1, 15);
        car.side = Math.sign(cars[car.target].x - car.x) || 1;
        car.until = t - begins + { cruise: from(1, 6), chase: from(2, 7), brake: from(0.4, 1.8), swerve: from(0.5, 1.4), weave: from(2, 7), spin: from(1.5, 4), park: from(3, 28), wrong: from(3, 22), pit: from(3, 9), off: from(1, 5), hold: from(6, 20) }[next];
        car.lane = pick([-3, -1.8, 0, 1.8, 3]);
      }
      const target = cars[car.target];
      let wanted = pace + (i - count / 2) * 0.6;
      // Nobody gets far away
      const middle = cars.reduce((s, c) => s + c.z, 0) / count;
      wanted = Math.max(12, wanted + Math.max(-16, Math.min(16, (middle - car.z) * 0.12)));
      car.brake = 0;
      car.throttle = 1;
      let across = (car.lane - car.x) * 1.2;
      let quick = 9;
      const heading = { yaw: 0, turn: 0 };
      switch (car.mode) {
        case "chase":
          across = Math.max(-5, Math.min(5, (target.x - car.x) * 3));
          if (target.z > car.z) wanted = target.v + car.closing;
          quick = 20;
          break;
        case "brake":
          wanted = 8;
          car.brake = fine(from(0.35, 1));
          car.throttle = 0;
          break;
        case "swerve":
          across = car.side * (2 + car.closing * 0.2);
          break;
        case "weave":
          across = (Math.floor(t / 0.7) % 2 ? 1 : -1) * 4.5;
          break;
        case "spin":
          wanted = 3;
          heading.yaw = car.yaw + 2.4 * dt * car.side;
          heading.turn = 2.4 * car.side;
          car.throttle = 0;
          car.brake = 0.3;
          quick = 12;
          break;
        case "park":
          wanted = 0;
          across = car.v < 3 ? 0 : across;
          car.brake = 1;
          car.throttle = 0;
          quick = 14;
          break;
        case "wrong":
          wanted = -14;
          quick = 25;
          heading.yaw = Math.PI;
          break;
        case "pit":
          wanted = 16;
          break;
        case "off":
          across = (9 * car.side - car.x) * 2;
          wanted = 28;
          break;
        case "hold":
          // In the way of whoever comes
          across = Math.max(-4, Math.min(4, (target.x - car.x) * 2));
          wanted = target.v - 1;
          break;
      }
      car.v = fine(car.v + Math.max(-quick * dt * 1.6, Math.min(quick * dt, wanted - car.v)));
      car.vx = fine(across);
      car.yaw = car.mode === "spin" || car.mode === "wrong" ? heading.yaw : Math.atan2(car.vx, Math.max(8, car.v)) * 0.6;
      car.turn = heading.turn;
      car.z = fine(car.z + car.v * dt);
      car.x = fine(car.x + car.vx * dt);
    }
    // Who touches whom
    const now = startsAt + t * 1000;
    const reports: unknown[] = [];
    for (let a = 0; a < count; a++)
      for (let b = a + 1; b < count; b++) {
        const p = cars[a];
        const q = cars[b];
        if (Math.abs(p.z - q.z) > 4.8 || Math.abs(p.x - q.x) > 2 || p.gone || q.gone) continue;
        const closing = rough(Math.hypot(p.v - q.v, p.vx - q.vx) * from(0.6, 1.1));
        const key = `${a}|${b}`;
        for (const [who, whom] of [[p, q], [q, p]] as const) {
          const last = recent.get(key + who.id) ?? -1e9;
          if (now - last < 1500 || chance(0.25)) continue;
          recent.set(key + who.id, now);
          const at = rough(now + from(-60, 60));
          steward.report(who.id, whom.id, at, closing, rough(now + 30));
          reports.push([cars.indexOf(who), cars.indexOf(whom), at, closing, rough(now + 30)]);
        }
        // The harder ones have an end
        const [back, front] = p.z < q.z ? [p, q] : [q, p];
        if (closing > 3 && chance(0.5)) {
          const hit = chance(0.8) ? front : back;
          hit.mode = pick(["spin", "off", "park", "brake"] as const);
          hit.side = pick([-1, 1]);
          hit.until = t - begins + from(1.5, 5);
        } else if (back.v > front.v) {
          [back.v, front.v] = [fine(front.v - 0.5), fine(back.v)];
        }
        if (back.mode === "chase" && chance(0.6)) back.mode = "cruise";
      }
    // Some leave, come back, or are home
    const told: unknown[] = [];
    if (chance(0.002)) {
      const i = Math.floor(dice() * count);
      cars[i].gone = !cars[i].gone;
      const at = rough(now + 30);
      if (cars[i].gone) steward.left(ids[i], at);
      else steward.back(ids[i]);
      told.push([cars[i].gone ? "left" : "back", i, at]);
    }
    if (t > begins + 40 && chance(0.001)) {
      const i = Math.floor(dice() * count);
      steward.finished(ids[i]);
      told.push(["finished", i]);
    }
    for (const [i, car] of cars.entries()) {
      if (car.gone || chance(0.03)) continue;
      const half = car.yaw / 2;
      const quat = [0, fine(Math.sin(half)), 0, fine(Math.cos(half))];
      const stamp = rough(now + car.clock);
      const arrival = rough(now + car.trip + (chance(0.15) ? from(0, 90) : from(0, 6)));
      const distance = rough(car.z + car.laps * lap);
      const silent = chance(0.004);
      const flags = (car.mode === "pit" ? 1 : 0) + (Math.abs(car.x) > 7 ? 2 : 0) + (car.mode === "park" && chance(0.1) ? 4 : 0) + (silent ? 8 : 0);
      const speed = rough(Math.hypot(car.v, car.vx) * 3.6);
      const along = rough(((car.z % lap) + lap) % lap);
      steward.ingest(
        ids[i],
        {
          timestampMs: stamp, pos: [car.x, 0, car.z], quat, linVel: [car.vx, 0, car.v], angVel: [0, car.turn, 0], speedKmh: speed, brake: car.brake,
          throttle: car.throttle, trackS: along, race: silent ? undefined : { id: RACE, dist: distance }, pit: !!(flags & 1), off: !!(flags & 2), hz: !!(flags & 4),
        },
        arrival,
      );
      said.push([i, stamp, arrival, car.x, car.z, quat[1], quat[3], car.vx, car.v, car.turn, speed, car.brake, car.throttle, along, distance, flags]);
    }
    const tick = rough(now + 100 + (chance(0.01) ? 3500 : 0));
    const calls = steward.tick(tick);
    steps.push([reports, told, said, tick, calls]);
  }
  games.push({
    game: n, lap, startsAt, truce, noTouches, count, exempt: exempt.map((id) => ids.indexOf(id)), steps,
    end: ids.map((id) => [steward.penaltyS(id), steward.disqualified(id) ? 1 : 0, steward.removed(id) ? 1 : 0]),
  });
}

// The yellow flags for who is in trouble ahead
const yellows: unknown[] = [];
const TEXTS: Record<string, number> = { stopped: 1, slow: 2, wrong_way: 3, off_track: 4, hazard: 5 };
for (let n = 0; n < (wide ? 400 : 12); n++) {
  const dice = random(77_000 + n * 7919);
  const from = (a: number, b: number) => a + (b - a) * dice();
  const chance = (p: number) => dice() < p;
  const lap = Math.round(from(700, 5000));
  const first = chance(0.3) ? rough(from(0, 200)) : 0;
  const flags = new MultiplayerFlags();
  const cars = Array.from({ length: 1 + Math.floor(dice() * 4) }, (_, i) => ({ id: `p${i}`, s: from(0, lap), lat: 0, v: 50, along: 50, hazard: false, until: 0, here: true, dist: from(-40, 400), own: null as number | null, racing: true }));
  let t = rough(from(-1, 15));
  let s = from(0, lap);
  const steps: unknown[] = [];
  for (let k = 0; k < 500; k++) {
    const dt = fine(from(0.02, 0.3));
    t = fine(t + dt);
    s = rough((s + 40 * dt) % lap);
    const here: FlagCar[] = [];
    for (const car of cars) {
      if (t > car.until) {
        car.until = t + from(0.3, 7);
        const what = Math.floor(dice() * 8);
        car.v = rough([50, 50, from(0, 3), from(2, 16), 30, from(10, 50), from(10, 30), 45][what]);
        car.along = what === 4 ? -car.v : rough(car.v * from(0.8, 1));
        car.lat = rough(what === 5 ? from(4, 16) : from(-4, 4));
        car.hazard = what === 6;
        car.own = chance(0.3) ? rough(from(4, 30)) : null;
        if (chance(0.04)) car.here = !car.here;
        if (chance(0.03)) car.racing = !car.racing;
      }
      car.s = rough((((car.s + car.along * dt + (chance(0.01) ? from(-300, 300) : 0)) % lap) + lap) % lap);
      car.dist = rough(car.dist + car.along * dt);
      if (car.here)
        here.push({ id: car.id, s: car.s, latM: car.lat, halfWidthM: 5, speedMs: car.v, alongMs: car.along, hazard: car.hazard, racing: car.racing, distM: car.dist, ownMs: car.own ?? undefined });
    }
    const racing = !chance(0.004);
    flags.update(dt, t, s, lap, here, racing, first);
    const feed = flags.feed(t) ?? [];
    steps.push([
      dt, t, s, racing ? 1 : 0, here.map((c) => [Number(c.id.slice(1)), c.s, c.latM, c.speedMs, c.alongMs, c.hazard ? 1 : 0, c.racing ? 1 : 0, c.distM, c.ownMs ?? null]),
      flags.yellow ? 1 : 0, flags.cause ? TEXTS[flags.cause] : 0, feed.map((m) => [m.id, m.kind === "green" ? 1 : 0]),
    ]);
  }
  yellows.push({ lap, first, steps });
}
process.stdout.write(JSON.stringify({ games, yellows }));
