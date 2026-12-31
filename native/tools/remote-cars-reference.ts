/**
 * Other players' cars as the web version's MultiplayerSyncManager draws them, on made-up networks: late packets, lost and
 * overtaken ones, pauses of the network and of this program, senders whose clocks run otherwise or begin anew, cars put
 * elsewhere, a server's bundles. And its bundled relay. For `tests/remote_cars_test.cpp`. From the repository's root:
 *
 *   npx tsx native/tools/remote-cars-reference.ts > native/tests/remote_cars_reference.json
 *
 * WIDE=1: ten times as many (LCD_REMOTE_CARS_REFERENCE=FILE). SHOW=NAME: that network's frames in full, on stderr
 */
import { encodeBundles, encodeState, decodeState, stateInfoJson, StateInfoMemory, statePacketsOf } from "../../src/lib/net/state-codec";
import { StateRelay } from "../../src/lib/net/state-relay";
import { sanitizePacket, type NetworkVehiclePacket } from "../../src/lib/net/wire";
import { MultiplayerSyncManager, type InterpolatedPeerState } from "../../src/lib/sim/multiplayer-sync";

const wide = Boolean(process.env.WIDE);
const show = process.env.SHOW;
const rngOf = (seed: number) => () => {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const hex = (b: Uint8Array) => Buffer.from(b).toString("hex");

const view = new DataView(new ArrayBuffer(8));
class Hash {
  a = 0x811c9dc5;
  add(x: number): void {
    view.setFloat64(0, Number.isNaN(x) ? NaN : x);
    for (const w of [view.getUint32(0), view.getUint32(4)]) {
      this.a = Math.imul(this.a ^ w, 0x01000193);
      this.a ^= this.a >>> 15;
    }
  }
  get value(): number {
    return this.a >>> 0;
  }
}

interface Network {
  name: string;
  seed: number;
  cars?: number;
  /** ms */
  trip?: number;
  jitter?: number;
  tail?: number;
  loss?: number;
  /** The network holds everything back for `ms`, every `every` */
  stall?: { every: number; ms: number };
  /** This program stands still so */
  freeze?: { every: number; ms: number };
  fps?: number;
  sendHz?: number;
  /** The senders' clocks: how far off, and how much faster (parts of a million) */
  clock?: number;
  drift?: number;
  /** A round trip is measured every so often (ms); none if absent */
  ping?: number;
  /** A sender begins anew: its clock and count from nothing, at these times (s) */
  restarts?: number[];
  /** A car is put elsewhere at these times (s), so far (m) */
  jumps?: [number, number][];
  /** Nothing is sent in between (s) */
  silences?: [number, number][];
  server?: boolean;
  /** Its clock is put right by so much (ms), at (s) */
  clockSteps?: [number, number][];
  seconds?: number;
}

const base: Network[] = [
  { name: "a good line", sendHz: 60, seconds: 8, seed: 1, trip: 25, jitter: 3, ping: 2000 },
  { name: "far away", seed: 2, trip: 140, jitter: 12, ping: 2000, clock: 543210.9, drift: 40 },
  { name: "nobody measures the way", seed: 3, trip: 60, jitter: 5 },
  { name: "one in twenty lost, some overtaken", sendHz: 60, seconds: 8, seed: 4, trip: 50, jitter: 40, loss: 0.05, ping: 2000 },
  { name: "a third lost", seed: 5, trip: 50, jitter: 8, loss: 0.35, ping: 2000 },
  { name: "long tails", seed: 6, trip: 40, tail: 60, ping: 2000 },
  { name: "terribly uneven", seed: 7, trip: 40, tail: 400, ping: 2000 },
  { name: "the network stands still", seed: 8, trip: 40, jitter: 4, stall: { every: 6000, ms: 700 }, ping: 2000 },
  { name: "it stands still for long", seed: 9, trip: 40, jitter: 4, stall: { every: 9000, ms: 2600 }, ping: 2000 },
  { name: "this program stands still", seed: 10, trip: 40, jitter: 4, freeze: { every: 5000, ms: 400 }, ping: 2000 },
  { name: "it stands still for long too", seed: 11, trip: 40, jitter: 4, freeze: { every: 8000, ms: 3000 }, stall: { every: 7000, ms: 300 }, ping: 2000 },
  { name: "slow pictures", seed: 12, trip: 40, jitter: 6, fps: 22, sendHz: 30, ping: 2000 },
  { name: "senders begin anew", seed: 13, trip: 40, jitter: 6, restarts: [4, 9, 9.4], ping: 2000 },
  { name: "they begin anew on a bad line", seed: 14, trip: 60, jitter: 45, loss: 0.1, restarts: [3, 8], ping: 2000 },
  { name: "put elsewhere", seed: 15, trip: 40, jitter: 6, jumps: [[3, 5], [6, 14], [9, 16], [12, 400]], ping: 2000 },
  { name: "silent for a while", seed: 16, trip: 40, jitter: 6, silences: [[3, 3.4], [5, 6.2], [8, 10.4], [12, 17.5]], ping: 2000, seconds: 22 },
  { name: "clocks put right", seed: 17, trip: 40, jitter: 3, clockSteps: [[4, 30], [7, 90], [10, 400], [13, -60], [16, -500]], ping: 2000, seconds: 20 },
  { name: "by a server", seed: 18, trip: 60, jitter: 10, server: true, sendHz: 20, cars: 5, ping: 5000 },
  { name: "by a server that stands still", seed: 19, trip: 60, jitter: 10, server: true, sendHz: 20, cars: 3, stall: { every: 5000, ms: 900 }, restarts: [6], ping: 5000 },
  { name: "by a server, with slow pictures", seed: 20, trip: 60, jitter: 10, server: true, sendHz: 60, cars: 3, fps: 12, restarts: [5], ping: 5000 },
];
const networks = wide ? base.flatMap((n) => Array.from({ length: 10 }, (_, i) => ({ ...n, name: `${n.name} ${i}`, seed: n.seed + 100 * i }))) : base;

function run(n: Network) {
  const rng = rngOf(n.seed);
  const seconds = n.seconds ?? 15;
  const start = 5000;
  let clock = start;
  const mgr = new MultiplayerSyncManager({ clock: () => clock });
  const inside = mgr as unknown as { addRttSample(p: string, rtt: number, at: number): void; takeServerStates(b: ArrayBuffer): void; hostId: string | null; activeRace: unknown; acceptsPeerPacketVehicle(): boolean; peers: Map<string, { lossPct: number; jitterMs: number }> };
  const packets: string[] = [];
  type Event = { t: number; order: number; do: () => (string | number)[] };
  const events: Event[] = [];
  let order = 0;
  const at = (t: number, f: Event["do"]) => events.push({ t, order: order++, do: f });
  const memory = new StateInfoMemory();
  const ids = Array.from({ length: n.cars ?? 2 }, (_, i) => (i === 1 && !n.server ? "bot_1" : `peer_${i}`));

  const trip = (sent: number) => {
    let d = (n.trip ?? 0) + (n.jitter ?? 0) * rng();
    if (n.tail) d += -Math.log(1 - rng()) * n.tail;
    let arrives = sent + d;
    if (n.stall) {
      const since = (sent - start) % n.stall.every;
      if (sent > start + n.stall.every && since < n.stall.ms) arrives = Math.max(arrives, sent - since + n.stall.ms + rng() * 5);
    }
    return arrives;
  };

  ids.forEach((id, c) => {
    // A drive: bends, brakes and crests
    const [w1, w2, w3, p1, p2] = [0.4 + rng(), 0.2 + rng() * 0.7, 1 + rng() * 2, rng() * 6, rng() * 6];
    const speed = 15 + rng() * 60;
    let [x, y, z, heading] = [100 * c, 5, 40 * c, rng() * 6];
    let [seq, zero] = [int(rng, 0, 3000), 0];
    let clockOff = (n.clock ?? 1000) * (1 + c * 0.7);
    const interval = 1000 / (n.sendHz ?? 25);
    let last = "";
    let infoAt = -1e9;
    let lastArrival = -1;
    for (let t = start; t < start + seconds * 1000; t += interval) {
      const s = (t - start) / 1000;
      const dt = interval / 1000;
      const v = speed * (0.6 + 0.4 * Math.sin(w1 * s + p1));
      const yaw = 0.9 * Math.sin(w2 * s + p2);
      heading += yaw * dt;
      x += -Math.sin(heading) * v * dt * -1;
      z += Math.cos(heading) * v * dt;
      y = 5 + Math.sin(w3 * s) * 0.4;
      for (const [js, far] of n.jumps ?? []) if (s >= js && s - dt < js) x += far;
      for (const r of n.restarts ?? [])
        if (s >= r + c * 0.6 && s - dt < r + c * 0.6) {
          seq = int(rng, 0, 4);
          zero = t;
          clockOff = rng() * 50;
        }
      for (const [js, by] of n.clockSteps ?? []) if (s >= js && s - dt < js) clockOff += by;
      if ((n.silences ?? []).some(([a, b]) => s >= a && s < b)) continue;
      const stamp = (t - zero) * (1 + (n.drift ?? 0) * 1e-6) + clockOff;
      const late = rng() * 6;
      const raw = {
        peerId: id, driverCode: "AAA", teamColorHex: "#123456", name: `Car ${c}`, trackId: "test_pad", vehicle: "lc26",
        timestampMs: stamp, sendDelayMs: late, seq: seq++, pos: [x, y, z], quat: [0, Math.sin(heading / 2), 0, Math.cos(heading / 2)],
        linVel: [Math.sin(heading) * v, 0.4 * w3 * Math.cos(w3 * s), Math.cos(heading) * v], angVel: [0, -yaw, 0], steerAngle: yaw * 0.2, throttle: (Math.sin(s) + 1) / 2, brake: rng(),
        wheelRPMs: [v * 30, v * 30, v * 31, v * 31], trackS: s * v, speedKmh: v * 3.6, hz: rng() < 0.01, fl: rng() < 0.01, pit: rng() < 0.01, off: rng() < 0.01,
        race: { id: "r", dist: s * v, fin: null, best: s > 7 ? 81000 : null, last: null },
      } as unknown as NetworkVehiclePacket;
      const info = stateInfoJson(raw);
      const withInfo = info !== last || t - infoAt >= 250;
      if (withInfo) [last, infoAt] = [info, t];
      const bytes = new Uint8Array(encodeState(raw, withInfo ? info : undefined));
      if (n.loss && rng() < n.loss) continue;
      let arrives = trip(t + late);
      // A server's socket keeps the order
      if (n.server) arrives = lastArrival = Math.max(arrives, lastArrival);
      const k = packets.push(hex(bytes)) - 1;
      at(arrives, () => {
        if (n.server) {
          inside.takeServerStates(encodeBundles([bytes])[0]);
          return ["s", k];
        }
        const d = decodeState(bytes, memory);
        if (!d.ok) return ["p", k];
        const pkt = sanitizePacket(d.packet)!;
        if (d.info) memory.set(pkt.peerId, d.info);
        mgr.ingestPacket(pkt, false, clock);
        return ["p", k];
      });
    }
    if (n.ping && !n.server && c !== 1)
      for (let t = start + 300; t < start + seconds * 1000; t += n.ping) {
        const rtt = 2 * (n.trip ?? 0) + (n.jitter ?? 0) * 2 * rng();
        at(t, () => (inside.addRttSample(id, rtt, clock), ["t", id, rtt]));
      }
  });
  inside.hostId = "peer_0";
  // The computer's drivers are there while a race is (the room's own rule, not looked at here)
  inside.activeRace = { id: "r", grid: ids };
  inside.acceptsPeerPacketVehicle = () => true;
  if (n.server && n.ping)
    for (let t = start + 300; t < start + seconds * 1000; t += n.ping) {
      const rtt = 2 * (n.trip ?? 0) + (n.jitter ?? 0) * 2 * rng();
      at(t, () => (inside.addRttSample("peer_0", rtt, clock), ["t", "peer_0", rtt]));
    }
  let t = start + 3.3;
  while (t < start + seconds * 1000 + 1000) {
    at(t, () => {
      const drawn = mgr.update(clock, null);
      const h = new Hash();
      for (const d of drawn) {
        said(d, h);
        const buf = inside.peers.get(d.peerId)!;
        h.add(buf.lossPct);
        h.add(buf.jitterMs);
      }
      if (show === n.name) console.error(clock, JSON.stringify(drawn.map((d) => [d.peerId, d.position.toArray(), d.quaternion.toArray(), d.linearVelocity.toArray(), d.stale, d.contactReady, d.desync])));
      return ["f", h.value, drawn.length];
    });
    t += 1000 / (n.fps ?? 60) + rng() * 2;
    if (n.freeze && Math.floor((t - start) / n.freeze.every) > Math.floor((t - 20 - start) / n.freeze.every)) t += n.freeze.ms;
  }
  events.sort((a, b) => a.t - b.t || a.order - b.order);
  // A program that stands still takes nothing in either: what came waits for it
  const log: (string | number)[][] = [];
  for (const e of events) {
    clock = Math.round(e.t * 1000) / 1000;
    log.push([clock, ...e.do()]);
  }
  return { name: n.name, server: Boolean(n.server), packets, log };
}

function int(rng: () => number, lo: number, hi: number): number {
  return Math.floor(lo + rng() * (hi - lo + 1));
}

function said(d: InterpolatedPeerState, h: Hash): void {
  for (const x of [...d.position.toArray(), ...d.quaternion.toArray(), ...d.linearVelocity.toArray(), d.yawRateRadS ?? 0, d.steerAngle, d.throttle, d.brake, ...d.wheelRPMs, d.trackS, d.speedKmh]) h.add(x);
  for (const f of [d.contactReady, d.stale, d.desync, d.hazard, d.inPit, d.offTrack, d.flash, d.bot]) h.add(f ? 1 : 0);
  h.add(d.race?.dist ?? -1);
}

// The relay: cars put in, messages out
const relays = Array.from({ length: wide ? 300 : 20 }, (_, k) => {
  const rng = rngOf(9000 + k);
  const relay = new StateRelay<string>();
  const steps: unknown[] = [];
  for (let i = 0; i < 6; i++) {
    const puts = Array.from({ length: int(rng, 0, 9) }, () => {
      const who = int(rng, 0, 4);
      const p = { ...madeUp(rng, who), seq: int(rng, 0, 9) };
      const from = rng() < 0.9 ? `link_${who}` : "server";
      const withInfo = rng() < 0.4;
      relay.put(from, p, withInfo);
      return [from, hex(new Uint8Array(encodeState(p, stateInfoJson(p)))), withInfo];
    });
    const drop = rng() < 0.2 ? `peer_${int(rng, 0, 4)}` : null;
    if (drop) relay.drop(drop);
    const out: [string, string][] = [];
    const size = relay.size;
    relay.flush(["link_0", "link_1", "link_7"], (to, b) => out.push([to, hex(new Uint8Array(b))]), (to, from) => to !== from && !(to === "link_7" && from === "server"));
    steps.push({ puts, drop, size, out });
  }
  return steps;
});
function madeUp(rng: () => number, who: number): NetworkVehiclePacket {
  const raw = {
    peerId: `peer_${who}`, driverCode: "AAA", teamColorHex: "#123456", timestampMs: rng() * 1e6, seq: 0, pos: [rng(), 0, 0], quat: [0, 0, 0, 1], linVel: [0, 0, 0], angVel: [0, 0, 0],
    steerAngle: 0, wheelRPMs: [0, 0, 0, 0], throttle: 0, brake: 0, trackS: 0, speedKmh: 0,
  } as unknown as NetworkVehiclePacket;
  const memory = new StateInfoMemory();
  const d = decodeState(statePacketsOf(encodeState(raw, stateInfoJson(raw)))[0], memory);
  return sanitizePacket(d.ok ? d.packet : null)!;
}

console.log(JSON.stringify({ networks: networks.map(run), relays }));
