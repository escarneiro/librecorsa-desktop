/**
 * How the web poses a car that somebody else drives (`poseOpponent` of its visual effects), frame after frame, for
 * tests/other_car_test.cpp: what the car is told, and the water it throws up.
 *
 * In a checkout of upstream's main with this folder and `native/tests` copied into it, from the repository's root:
 *   npx tsx native/tools/other-car-reference.ts > native/tests/other_car_reference.json
 */
import * as THREE from "three";
import { SimVisualFxManager } from "../../src/lib/sim/visual-fx";

let seed = 806;
const random = () => {
  // mulberry32
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const within = (lo: number, hi: number) => lo + (hi - lo) * random();

const pose = (SimVisualFxManager.prototype as unknown as { poseOpponent(this: unknown, entry: unknown, peer: unknown, dt: number): void }).poseOpponent;

const drives = [];
for (const reachM of [90, 130, 170]) {
  const told: unknown[] = [];
  const sprayed: unknown[] = [];
  const rig = {
    root: new THREE.Group(),
    updateFromTelemetry(t: Record<string, never>, pitch: number, roll: number, turned: number, _dt: number, wheels?: { lod: number }) {
      told.push([pitch, roll, turned, t.gear, t.rpm, ...(t.brakeTempsC as number[]), wheels?.lod]);
    },
  };
  const player = new THREE.Vector3();
  const fx = {
    playerPosValid: true,
    playerPos: player,
    playerPosSeen: true,
    graphicsQuality: reachM === 90 ? "low" : reachM === 130 ? "medium" : "high",
    simplerOpponents: false,
    carPoolOn: false,
    frameNo: 1,
    wetness: 0,
    opponentLampsOn: false,
    spray: {
      reachM,
      emitCar(_id: string, _dt: number, wheels: THREE.Vector3[], fwd: THREE.Vector3, vel: THREE.Vector3, wetness: number, lamp: number, share: number) {
        sprayed.push([wheels.map((w) => w.toArray()), fwd.toArray(), vel.length(), wetness, lamp, share]);
      },
    },
    sprayFwd: new THREE.Vector3(),
    sprayRight: new THREE.Vector3(),
    sprayVel: new THREE.Vector3(),
    sprayWheels: [0, 1, 2, 3].map(() => new THREE.Vector3()),
  };
  const entry = { rig, vis: { drawn: true }, wheelRot: 0, ownBody: true };
  const peer = {
    peerId: "a", vehicle: "vw-scirocco-gtx", position: new THREE.Vector3(within(-500, 500), within(-5, 40), within(-500, 500)),
    quaternion: new THREE.Quaternion(), wheelRPMs: [Number.NaN], speedKmh: within(0, 200), brake: 0, throttle: 0, steerAngle: 0,
    wheels: { tyres: [], ground: null }, gear: undefined as number | undefined, rpm: undefined as number | undefined, flash: false,
  };
  const frames = [];
  let away = within(0, 60);
  for (let f = 0; f < 90; f++) {
    const dt = f % 17 === 16 ? 0 : within(0.004, 0.05);
    if (random() < 0.15) peer.brake = random() < 0.5 ? 0 : random();
    if (random() < 0.15) peer.throttle = peer.brake > 0 ? 0 : random();
    peer.steerAngle = within(-0.4, 0.4);
    peer.speedKmh = Math.max(0, Math.min(320, peer.speedKmh + within(-15, 15)));
    peer.wheelRPMs[0] = f % 30 < 15 ? Number.NaN : within(0, 2500);
    peer.gear = f % 40 < 20 ? undefined : Math.floor(within(1, 7));
    peer.rpm = f % 40 < 20 ? undefined : within(2000, 9000);
    peer.quaternion.setFromEuler(new THREE.Euler(within(-0.1, 0.1), within(-3, 3), within(-0.1, 0.1)));
    away = Math.max(0, away + within(-14, 15));
    player.copy(peer.position).add(new THREE.Vector3(away, 0, 0));
    fx.wetness = random() < 0.2 ? within(0, 0.12) : random();
    fx.opponentLampsOn = random() < 0.5;
    const before = sprayed.length;
    pose.call(fx, entry, peer, dt);
    frames.push({
      dt, brake: peer.brake, throttle: peer.throttle, steer: peer.steerAngle, kmh: peer.speedKmh,
      wheelRpm: Number.isNaN(peer.wheelRPMs[0]) ? null : peer.wheelRPMs[0], gear: peer.gear ?? null, rpm: peer.rpm ?? null,
      quaternion: peer.quaternion.toArray(), away: peer.position.distanceTo(player), wetness: fx.wetness, lamps: fx.opponentLampsOn,
      told: told.at(-1), sprayed: sprayed.length > before ? sprayed.at(-1) : null,
    });
  }
  drives.push({ reachM, at: peer.position.toArray(), frames });
}
console.log(JSON.stringify({ drives }));
process.exit(0);
