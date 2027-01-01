/**
 * Touches between players in a room of the web version, for tests/online_contact_test.cpp: when a car lets the others
 * through (`mp-contact.ts`), fair play (`contact-guard.ts`), and what the player's car takes of a touch
 * (`resolvePlayerVsRemoteCar`), each from made-up cars and moments.
 *
 * In a checkout of upstream's main with this folder copied into it, from the repository's root:
 *   npx tsx native/tools/online-contact-reference.ts > native/tests/online_contact_reference.json
 */
import * as THREE from "three";
import { remoteContactBox, resolvePlayerVsRemoteCar } from "../../src/lib/sim/ai-opponents";
import { ClearHold, HazardState, PairGuard } from "../../src/lib/sim/contact-guard";
import { evaluatePeerContact, inOpeningLapGhost, LocalContactSafety, openingLapGhostCountdown } from "../../src/lib/sim/mp-contact";
import type { InterpolatedPeerState } from "../../src/lib/sim/multiplayer-sync";
import type { SimulatorCar } from "../../src/lib/sim/simulator-car";
import type { VehicleModelId } from "../../src/types/f1";

/** mulberry32 */
function random(seed: number) {
  let a = seed >>> 0;
  return () => {
    a = (a + 0x6d2b79f5) >>> 0;
    let t = a;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}
const dice = random(116);
const from = (a: number, b: number) => a + (b - a) * dice();
const pick = <T>(of: readonly T[]): T => of[Math.floor(dice() * of.length)];
const chance = (p: number) => dice() < p;
const list = <T>(n: number, make: (i: number) => T): T[] => Array.from({ length: n }, (_, i) => make(i));

// --- A car that lets all through. Each line: what is so now, for some moments, and the answer of each of them

const REASONS = [null, "spawn", "pitlane", "paused", "afk"];
const safety = list(60, () => {
  const s = new LocalContactSafety();
  let now = from(0, 1e6);
  return list(12, () => {
    const order = pick(["", "", "", "put", "clear"]);
    if (order === "put") s.armSpawnProtection(now);
    if (order === "clear") s.clearSpawnProtection();
    const it = { paused: chance(0.1), inPitlane: chance(0.12), speed: pick([0, 1.49, 1.5, 1.51, 40]), driven: chance(0.2), held: chance(0.1), nearest: pick([0, 5.99, 6, 6.01, 50, null]) };
    const step = pick([0.016, 0.1, 0.5, -1]);
    const said = list(20, () => {
      now += Math.max(0, step) * 1000;
      const r = s.update({ nowMs: now, dtS: step, paused: it.paused, inMenu: false, inPitlane: it.inPitlane, speedMs: it.speed, hasInput: it.driven, gridHeld: it.held, nearestPeerDistM: it.nearest ?? Infinity });
      return REASONS.indexOf(r.reason);
    });
    return { order, now, step, ...it, said };
  });
});

// --- A car that is a danger

const hazards = list(80, () => {
  const h = new HazardState();
  const lap = pick([0, 900, 5000]);
  let s = from(0, Math.max(1, lap));
  return {
    lap,
    parts: list(8, () => {
      const speed = pick([0, 3, 5.4, 5.6, 8.9, 9, 9.1, 60]);
      const way = pick([1, 1, 1, -1, -1.6]);
      const usual = pick([null, 0, 10, 12, 80]);
      const off = chance(0.15);
      const step = pick([0.016, 0.05, 0.1, 0]);
      const jump = chance(0.2) ? from(-lap, lap) : 0;
      s += jump;
      const at: number[] = [];
      const said = list(18, () => {
        s += speed * way * step;
        if (lap > 0) s = ((s % lap) + lap) % lap;
        at.push(s);
        h.update(step, { speedMs: speed, trackS: s, lapLengthM: lap, offTrack: off, ownMs: usual === null ? undefined : () => usual });
        return (h.flag ? 1 : 0) + (h.ghost ? 2 : 0);
      });
      return { speed, usual, off, step, at, said };
    }),
  };
});

// --- Pairs. The first of them is this player's: x, z, its speeds, its brake (null: not known)

const pairs = list(500, () => {
  const p = new PairGuard();
  const clear = new ClearHold();
  return list(6, () => {
    const away = pick([0, 2, 5.5, 5.99, 6.01, 8, 12, 29.9, 30.1]);
    const way = from(0, 2 * Math.PI);
    const to = [Math.sin(way), Math.cos(way)];
    const x = from(-900, 900);
    const z = from(-900, 900);
    const base = from(0, 70);
    const closing = pick([-3, 3, 4.9, 5.1, 6.9, 7.1, 10.9, 11.1, 13.9, 14.1, 40]);
    const mine = chance(0.5);
    const askew = pick([0, 0, 0.05, 0.15, 0.3]) * pick([-1, 1]);
    const along = (v: number, turn: number) => [v * Math.sin(way + turn), v * Math.cos(way + turn)];
    const brake = () => pick([null, 0, 0.09, 0.1, 0.11, 1]);
    const own = [x, z, ...along(base + (mine ? closing : 0), mine ? askew : 0), brake()] as const;
    const other = [x + to[0] * away, z + to[1] * away, ...along(base - (mine ? 0 : closing), mine ? 0 : askew), brake()] as const;
    const lets = chance(0.1);
    const hazard = chance(0.1);
    const guard = (b: typeof own) => ({ x: b[0], z: b[1], vx: b[2], vz: b[3], ...(b[4] === null ? {} : { brake: b[4] }) });
    const apart = p.update(guard(own), guard(other), lets, hazard);
    return { own, other, lets, hazard, said: [apart, p.ram, clear.blocks("x", own[0], own[1], other[0], other[1])] };
  });
});

// --- The first lap's truce

const truces = list(600, () => {
  const lap = pick([900, 5000, 6000, 13626]);
  const distance = pick([from(-200, lap), Math.min(lap, 6000) - from(-1, 250), Math.min(lap, 6000)]);
  const speed = pick([0, 4.9, 5.1, from(0, 90)]);
  return [distance, speed, lap, inOpeningLapGhost(distance, lap), openingLapGhostCountdown(distance, speed, lap)];
});

// --- Whether two touch: every case there is

const bits = (n: number, i: number) => (n >> i & 1) === 1;
const verdicts: number[] = [];
for (let n = 0; n < 1 << 13; n++) {
  const race = bits(n, 7);
  const v = evaluatePeerContact({
    collisionMode: bits(n, 0) ? "off" : "on",
    localSafetyGhost: bits(n, 1),
    peer: { isAiPeer: false, contactReady: !bits(n, 2), stale: bits(n, 3), desync: bits(n, 4), hazard: bits(n, 5), inPitlane: bits(n, 6) },
    race: race ? { sameRace: bits(n, 8), phase: bits(n, 9) ? "racing" : "lights", collisionsActiveWithPeer: bits(n, 10), finished: bits(n, 11), guardBlocked: bits(n, 12), guardRammed: bits(n, 12) && bits(n, 6) !== bits(n, 3) } : null,
  });
  verdicts.push((v.solid ? 1 : 0) + (v.passThrough ? 2 : 0));
}

// --- Touches. A car: x, y, z, its turn's quaternion, its speed forwards and to the left, its turning (+ right)

const MODELS: (VehicleModelId | undefined)[] = ["vw-scirocco-gtx", "nissan-r33-jgtc", "nissan-r32-jtcc", undefined];
const touches = list(1200, () => {
  const heading = from(-Math.PI, Math.PI);
  const turned = (h: number) => new THREE.Quaternion().setFromEuler(new THREE.Euler(from(-0.1, 0.1), h, from(-0.1, 0.1), "YXZ"));
  const at = new THREE.Vector3(from(-2000, 2000), from(-20, 20), from(-2000, 2000));
  const q = turned(heading);
  const box = remoteContactBox(pick(MODELS));
  const own = { at: at.toArray(), q: q.toArray(), forwards: from(-5, 80), left: from(-4, 4), turning: from(-1.5, 1.5), mass: from(700, 1700), inertia: from(900, 3000), box: [box.halfLengthM, box.halfWidthM, box.centreAheadM] };
  const model = pick(MODELS);
  const way = heading + from(-Math.PI, Math.PI);
  const near = pick([from(0, 6), from(1.6, 2.2), from(4, 5.2)]);
  const otherAt = new THREE.Vector3(at.x + Math.sin(way) * near, at.y + pick([0, from(-0.5, 0.5), from(-3, 3)]), at.z + Math.cos(way) * near);
  const oq = turned(heading + pick([from(-0.2, 0.2), from(-3.2, 3.2)]));
  const speed = own.forwards + from(-15, 15);
  const velocity = new THREE.Vector3(Math.sin(heading) * speed + from(-4, 4), 0, Math.cos(heading) * speed + from(-4, 4));
  const turning = from(-1.5, 1.5);
  const step = pick([1 / 60, 1 / 144, 0.05, 0, -1]);
  let shove: number[] | null = null;
  const car = {
    worldPosition: at, worldQuaternion: q, vxMs: own.forwards, vyMs: own.left, yawRateRadS: own.turning, contactMassKg: own.mass, contactYawInertiaKgM2: own.inertia, contactBox: box,
    applyRigidBodyCollision: (...by: number[]) => { shove = by; },
  } as unknown as SimulatorCar;
  const remote = { position: otherAt, quaternion: oq, linearVelocity: velocity, yawRateRadS: turning, vehicle: model, contactReady: true } as unknown as InterpolatedPeerState;
  resolvePlayerVsRemoteCar(car, remote, step);
  return { own, other: { model: model ?? null, at: otherAt.toArray(), q: oq.toArray(), velocity: [velocity.x, velocity.z], turning }, step, shove };
});

process.stdout.write(JSON.stringify({ safety, hazards, pairs, truces, verdicts, touches }) + "\n");
