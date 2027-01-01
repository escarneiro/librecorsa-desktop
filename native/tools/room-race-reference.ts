/**
 * Races in a room as the web version's `MultiplayerRace` sees them, for tests/room_race_test.cpp: made-up cars on a
 * made-up lap, each with the web's own race for its computer, their packets late and lost, their clocks a little apart;
 * drivers who leave, retire, come back, watch, and hosts who step out. Of one or two of the computers all that they were
 * told is written down, and what the race was then. In a checkout of upstream's main with this folder copied into it, from
 * the repository's root:
 *
 *   npx tsx native/tools/room-race-reference.ts > native/tests/room_race_reference.json
 *
 * Of each moment only a hash of its numbers is kept; FULL=1 keeps them all, ONLY=N one race, PART=0 to 9 a tenth of them, WIDE=1 makes many more
 * (LCD_ROOM_RACE_REFERENCE=FILE).
 *
 * The later races have race control: a steward, a race director's calls and flags, penalties to serve, required stops.
 * For them the checkout's `src/lib/net/steward` and the race control of its `race-session.ts` are upstream's of
 * `bac648e5e`.
 */
import * as THREE from "three";
import { MultiplayerRace, placePeersWhereDrawn } from "../../src/lib/sim/race-session";
import type { InterpolatedPeerState, PeerRaceProgress, RaceStartInfo } from "../../src/lib/sim/multiplayer-sync";
import type { FinishMessage, ResultMessage } from "../../src/lib/net/official-result";
import type { DirectorAction, RaceFlagRequest, StewardCall } from "../../src/lib/net/wire";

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
const round = (x: number) => Math.round(x * 1000) / 1000;

const view = new DataView(new ArrayBuffer(8));
/** As tests/fingerprint.hpp */
const hash = (numbers: readonly number[]): string => {
  let a = 0x811c9dc5;
  let b = 0x1234567;
  for (const y of numbers) {
    view.setFloat64(0, y);
    for (const word of [view.getUint32(0), view.getUint32(4)]) {
      a = Math.imul(a ^ word, 0x01000193);
      a ^= a >>> 15;
      b = Math.imul(b ^ word, 0x5bd1e995);
      b ^= b >>> 13;
    }
  }
  return (a >>> 0).toString(16) + "." + (b >>> 0).toString(16);
};

const NONE = -999;
const num = (x: number | null | undefined) => x ?? NONE;
const TYRES = ["soft", "medium", "hard", "intermediate", "wet"];
const WHY: Record<string, number> = { damage: 0, collision: 1, wall: 2, suspension: 3, track_limits: 4, time_limit: 5, disconnected: 6, race_control: 7 };
const KINDS = ["investigation", "nfa", "warning", "time_penalty", "dq", "pits", "removed", "ghost", "drive_through", "stop_go", "served", "cleared", "message"];
const REASONS = ["collision", "punt", "contact", "wrong_way", "blocking", "weaving", "brake_test", "incident_limit", "blue_flag", "race_director", "fcy", "vsc", "red_flag", "neutral_pass", "unserved", "mandatory_stop"];
const FLAGS = ["fcy", "red", "chequered"];
const peerNumber = (id: string | undefined) => (id === undefined ? NONE : id[0] === "w" ? 100 : Number(id.slice(1)));
const callNumbers = (c: StewardCall) => [
  c.n, KINDS.indexOf(c.kind), REASONS.indexOf(c.reason), peerNumber(c.peer), c.atS, peerNumber(c.other), num(c.seconds), num(c.ghostS), num(c.ghostUntilS),
  c.next === undefined ? NONE : KINDS.indexOf(c.next), num(c.inS), num(c.withinLaps), num(c.clears), (c.text ?? "").length, c.all ? 1 : 0,
];
const STAGES = ["formation", "ready", "three", "two", "one"];
const why = (w: string | undefined) => (w === undefined ? NONE : (WHY[w] ?? 99));

const letters = (code: string) => [...code].reduce((sum, c) => sum * 256 + c.charCodeAt(0), 0);

// A car that came back has as many laps left for its penalties as the host said then. The web counts them from there
// again with every call that comes later: it is shown too many, or too few after a way back to the pits
interface Serves {
  rejoin: { state: string; serve: { n: number; laps: number }[] } | null;
  ownToServe: Map<number, { byLaps: number }>;
  lapClock: { distM: number };
  lapLengthM: number;
  served?: Map<number, number>;
}
(MultiplayerRace.prototype as unknown as { fixServeLaps(this: Serves): void }).fixServeLaps = function () {
  if (this.rejoin?.state !== "done") return;
  const laps = Math.max(0, Math.floor(this.lapClock.distM / this.lapLengthM));
  this.served ??= new Map(this.rejoin.serve.map((s) => [s.n, laps + s.laps]));
  for (const [n, byLaps] of this.served) {
    const own = this.ownToServe.get(n);
    if (own) own.byLaps = byLaps;
  }
};

type Status = ReturnType<MultiplayerRace["status"]>;

interface Car {
  id: string;
  name: string;
  code: string;
  color: string;
  race: MultiplayerRace;
  s: number;
  speed: number;
  pace: number;
  off: number;
  inPit: boolean;
  /** Its program is gone */
  gone: boolean;
  driving: boolean;
  /** It isn't in the race, only looks on */
  looksOn: boolean;
  /** Come back in the middle of the race */
  late: boolean;
  clock: number;
  log: unknown[][] | null;
  events: unknown[];
  /** Where it was when its laps were last counted */
  was: number;
  kept: boolean;
  penalty: number;
  /** Of race control's calls, those written down */
  told: number;
  flaggedAt: number | null;
  /** What it told, newest last */
  sent: { at: number; state: InterpolatedPeerState }[];
}

const wide = process.env.WIDE === "1";
const full = process.env.FULL === "1";
const plain = wide ? 300 : 16;
const races = plain + (wide ? 500 : 9);
const out: unknown[] = [];

for (let n = 0; n < races; n++) {
  if (process.env.ONLY && Number(process.env.ONLY) !== n) continue;
  if (process.env.PART && n % 10 !== Number(process.env.PART)) continue;
  const dice = random(1170 + n * 7919);
  const from = (a: number, b: number) => a + (b - a) * dice();
  const chance = (p: number) => dice() < p;
  const pick = <T,>(of: readonly T[]): T => of[Math.floor(dice() * of.length)];

  const timed = n % 6 === 5;
  const lap = round(n % 9 === 4 ? from(6200, 7200) : from(500, 1900));
  const rolling = n % 3 === 1;
  const cars = 2 + Math.floor(dice() * 6);
  const ids = Array.from({ length: cars }, (_, i) => `p${i}`);
  const grid = [...ids].sort(() => dice() - 0.5);
  const lookers = chance(0.3) ? ["w0"] : [];
  const ghosts = chance(0.2) ? [pick(ids)] : [];
  const controlled = n >= plain;
  function control() {
    return {
      // Long enough to serve something in
      laps: lap > 6000 ? 2 : 5 + Math.floor(dice() * 6),
      rules: { preset: "classic", trackLimits: "off", penalties: chance(0.85), damage: "off", stewards: chance(0.75), ...(chance(0.5) ? { pitStops: 1 + Math.floor(dice() * 2) } : {}) },
    };
  }
  const start: RaceStartInfo = {
    id: `race-${n}`,
    lightsStartHostMs: 30_000,
    holdMs: Math.round(from(300, 2500)),
    laps: lap > 6000 ? 1 + Math.floor(dice() * 2) : 1 + Math.floor(dice() * 6),
    ...(timed ? { raceMinutes: 5 } : {}),
    collisions: pick(["on", "off", "ghost_lap1", "protected"] as const),
    carClass: "any",
    trackId: "made_up",
    grid,
    ...(rolling ? { startType: "rolling" as const } : {}),
    ...(chance(0.3) ? { qualifying: grid.map((peer) => ({ peer, ms: chance(0.8) ? Math.round(from(20_000, 60_000)) : null })) } : {}),
    ...(n >= plain ? control() : {}),
    ...(ghosts.length > 0 ? { ghostedPeers: ghosts, ...(chance(0.5) ? { probationPeers: ghosts } : {}) } : {}),
  } as RaceStartInfo;
  const pit = chance(0.6) ? pick([20, 50, 60, 80, 130]) : null;
  const names = ["Ann Lee", "Alan Prost", "Alain Prost", "Bob", "Zoë K.", "Max", "山田", "Alice"];
  const roster = [...ids, ...lookers].map((id, i) => ({ peerId: id, name: names[i], code: chance(0.5) ? "ALA" : `C${i}X`, color: `#${(1 + i).toString(16).repeat(6).slice(0, 6)}` }));
  const known = !controlled && chance(0.15) ? roster.slice(0, -1) : roster;

  const project = (x: number) => ({ s: ((x % lap) + lap) % lap });
  const results: { from: string; msg: ResultMessage }[] = [];
  const finishes: { from: string; msg: FinishMessage }[] = [];
  /** Race control's calls that are on their way, and what cars found out about themselves under a flag */
  const calls: StewardCall[] = [];
  const breaches: { from: string; msg: { n: number; why: "fcy" | "vsc" | "red" | "pass" } }[] = [];
  const exempt = controlled && chance(0.3) ? [pick(ids)] : [];
  const watched = new Set<string>([pick(ids), ids[0], ...lookers].slice(0, 2 + lookers.length));
  const field: Car[] = [];

  const join = (r: (typeof roster)[number], late: boolean): Car => {
    const looksOn = lookers.includes(r.peerId);
    const slot = grid.indexOf(r.peerId);
    const race = new MultiplayerRace(start, lap, r.peerId, { name: r.name, code: r.code, color: r.color }, late ? roster : known, { spectating: looksOn, pitLane: pit !== null });
    const pace = round(from(38, 75));
    const car: Car = {
      id: r.peerId, name: r.name, code: r.code, color: r.color, race, looksOn, late, pace,
      s: round((((rolling ? -60 : -9) - (rolling ? 14 : 8) * Math.max(0, slot)) % lap) + lap),
      speed: 0, off: 0, inPit: false, gone: false, driving: true, clock: round(from(-40, 40)), log: null, events: [], was: 0, kept: false, penalty: 0, told: 0, flaggedAt: null, sent: [],
    };
    car.was = car.s;
    if (r.peerId === "p0") race.collectResults((msg) => results.push({ from: r.peerId, msg }));
    if (r.peerId === "p0" && controlled) {
      if (start.rules?.stewards) race.runStewards((call) => calls.push(call), exempt);
      race.runDirector((call) => calls.push(call));
    }
    race.onFlagPenalty = (msg) => breaches.push({ from: r.peerId, msg });
    race.onFinish = (msg) => finishes.push({ from: r.peerId, msg });
    if (late) race.beginRejoin();
    else if (!looksOn) race.lapClock.reset(car.s);
    const roll = rolling ? round(from(3, 30)) : 0;
    if (rolling && !late && !looksOn) race.startRollingFormation(roll, pit);
    if (watched.has(r.peerId)) {
      car.log = [];
      out.push({ race: n, me: r.peerId, start, lap, pit, roster: late ? roster : known, all: roster, own: r, looksOn, late, host: r.peerId === "p0", ...(controlled ? { controlled, exempt } : {}), s: car.s, roll, frames: car.log });
    }
    return car;
  };
  for (const r of roster) field.push(join(r, false));
  /** Asked for the host's record of their car */
  let asked: { peer: string; at: number }[] = [];

  const step = timed ? 0.7 : lap > 6000 ? 0.45 : 0.22;
  let present = roster.map((r) => r.peerId);
  let t = 27;
  let over = 0;
  const host = () => field[0];
  for (let k = 0; k < (controlled && !wide ? 900 : 2600) && over < 12; k++) {
    // Seldom long
    t += step * from(0.5, 1.5) * (chance(0.01) ? 8 : 1);
    const begins = (rolling ? 30 : 35) + (rolling ? 0 : start.holdMs / 1000);
    // Somebody leaves the room, and some come back
    if (chance(0.004)) {
      const who = pick(ids.slice(1));
      if (who) {
        const car = field[ids.indexOf(who)];
        car.gone = !car.gone;
        if (!car.gone && t > begins + 2) {
          const again = join(roster[ids.indexOf(who)], true);
          again.sent = [];
          // All that was called before, for its own account
          if (controlled) {
            for (const call of host().race.allCalls()) {
              again.race.applyStewardCall(call, true);
              again.events.push(["call", call, true]);
            }
            const flag = host().race.raceFlag;
            again.race.setRaceFlag(flag);
            again.events.push(["flag", flag]);
          }
          field[ids.indexOf(who)] = again;
          asked.push({ peer: who, at: t + from(0.2, 2) });
        }
        present = roster.map((r) => r.peerId).filter((id) => !field[roster.findIndex((r) => r.peerId === id)].gone);
        for (const c of field) if (!c.gone) { c.race.setPresent(present); c.events.push(["present", present]); }
      }
    }
    asked = asked.filter((a) => {
      if (a.at > t) return true;
      const car = field[ids.indexOf(a.peer)];
      const record = host().race.rejoinRecord(a.peer);
      host().events.push(["record", a.peer, record]);
      if (car.gone) return false;
      if (record && car.race.rejoinWaiting) {
        const sent = { ...record, best: record.best ?? null };
        car.race.takeRejoinRecord(sent);
        car.events.push(["told", sent]);
      }
      return false;
    });

    if (controlled) direct();
    for (const car of field) {
      if (car.gone) continue;
      const race = car.race;
      const hostNow = round((t + (chance(0.02) ? from(-0.5, 0.5) : 0)) * 1000 + car.clock);
      const frame = race.frame(hostNow);
      const told = frame.phase === "racing" && race.takeRejoin();
      if (told) {
        car.s = round(from(0, lap));
        race.resumeAt(car.s, frame.raceTimeS, told);
        car.was = car.s;
        car.events.push(["on", car.s]);
      }
      // It drives
      const finished = race.lapClock.finishTimeS !== null;
      const racing = frame.phase === "racing" && !car.looksOn && !race.selfRetired && !race.rejoinWaiting;
      if (racing) {
        car.pace = Math.max(12, Math.min(90, car.pace + from(-1.5, 1.5)));
        if (chance(0.004)) car.off = from(2, 14);
        car.off = Math.max(0, car.off - step);
        const wanted = finished ? 25 : car.off > 0 ? 2 : race.rollingTargetPaceMs ?? car.pace;
        car.speed = round(car.speed + (wanted - car.speed) * Math.min(1, step * 0.8));
        car.s = round((((car.s + car.speed * step) % lap) + lap) % lap);
        if (chance(controlled ? (car.inPit ? 0.06 : 0.02) : 0.006)) car.inPit = !car.inPit;
        if (controlled && car.inPit) {
          // To stand there, or through
          car.speed = chance(0.7) ? round(Math.max(0, car.speed - 6)) : car.speed;
          if (chance(0.3)) car.speed = 0;
        }
        if (controlled && race.raceFlag && chance(0.5)) car.pace = Math.max(12, car.pace - from(0, 8));
        if (chance(0.004)) { race.lapClock.invalidateCurrentLap(); car.events.push(["spoil"]); }
        if (chance(0.003)) car.penalty += pick([5, 10]);
        if (chance(0.0008) && car.id !== "p0") { race.retire("damage"); car.events.push(["retire"]); }
      } else if (!finished) car.speed = 0;
      if (controlled && !car.kept && racing && race.stewards.takePitsOrder()) {
        // To its box, and the distance back to it is lost
        const box = round(from(0, lap));
        const L = lap;
        const back = (((car.was - box) % L) + L) % L;
        race.lapClock.rewindTo(box, race.raceTimeS, race.lapClock.distM - back);
        race.lapClock.invalidateCurrentLap();
        car.s = car.was = box;
        car.speed = 0;
        car.events.push(["box", box]);
      }
      if (!car.kept) {
        race.penaltyS = car.penalty;
        race.compound = pick(["soft", "soft", "soft", "wet"] as const);
        race.trackLimitStrikes = Math.floor(car.penalty / 5);
        race.selfDisqualified = car.penalty > 25;
        race.playerInPit = car.inPit;
        if (racing && !race.selfRetired) race.lapClock.update(car.s, frame.raceTimeS, race.lapsToRun(frame.raceTimeS), race.flagOut);
        if (racing && !race.selfRetired) car.was = car.s;
      }
      const results0 = results.length;
      const finishes0 = finishes.length;
      const gaveUp = race.selfRetired;
      // By its id: the web names it by a code that another car may have too
      const owed = (race as unknown as { passJudge: { first(): { id: string } | null } }).passJudge.first()?.id;
      const st: Status | null = car.kept ? null : race.status(frame, car.speed);
      // Before the others' next packets, as the picture is
      const mayOpen = !car.looksOn && race.raceRulesActive && race.detectionEarnedFor({ overtakingRules: "drs-rear" });
      const mayOvertake = !car.looksOn && race.raceRulesActive && race.detectionEarnedFor({ overtakingRules: "straight-mode-2026" });
      const said = race.progress();
      // What the others will hear, some of it late
      const v = car.speed;
      if (!race.rejoinWaiting && !car.looksOn && chance(0.95))
        car.sent.push({
          at: t + from(0.02, 0.12),
          state: {
            peerId: car.id, driverCode: car.code, teamColorHex: car.color, name: car.name,
            position: new THREE.Vector3(car.s, 0, 0), trackS: round(car.s), speedKmh: round(v * 3.6),
            race: car.kept ? { ...said, id: "practice" } : said,
            hazard: chance(0.02), inPit: car.inPit, offTrack: chance(0.02), stale: chance(0.01), desync: chance(0.01),
          } as unknown as InterpolatedPeerState,
        });
      // What it hears
      const peers: InterpolatedPeerState[] = [];
      for (const other of field) {
        if (other === car || other.gone) continue;
        while (other.sent.length > 6) other.sent.shift();
        const newest = other.sent.filter((p) => p.at <= t).at(-1);
        if (!newest || chance(0.01)) continue;
        const ahead = newest.state.speedKmh / 3.6 * (t - newest.at) + (chance(0.01) ? from(-80, 80) : 0);
        const x = round(newest.state.trackS + ahead);
        peers.push({ ...newest.state, position: new THREE.Vector3(x, 0, 0) });
      }
      const row = peers.map((p) => {
        const r = p.race as PeerRaceProgress;
        return [
          p.peerId, p.position.x, p.trackS, p.speedKmh,
          (p.hazard ? 1 : 0) + (p.inPit ? 2 : 0) + (p.offTrack ? 4 : 0) + (p.stale ? 8 : 0) + (p.desync ? 16 : 0),
          r.id === start.id ? 1 : 0, r.dist, r.fin, r.laps ?? null, r.best, r.last ?? null, r.pen ?? null, r.cmp ?? null, r.tu ?? null, r.ret === 1 ? 1 : 0,
        ];
      });
      const placed = peers.map((p) => ({ ...p }));
      placePeersWhereDrawn(placed, (x) => project(x), lap);
      let goesOn: boolean | null = null;
      if (car.kept) goesOn = race.keepBook(hostNow, placed.filter((p) => p.race?.id === start.id));
      else race.ingestPeers(placed, frame.phase === "racing" ? frame.raceTimeS : 0);
      let own: unknown = null;
      if (controlled) {
        // What the steward hears of it
        if (racing && chance(0.95) && !(car.id === "p0" && race.selfRetired)) {
          const stamp = car.id === "p0" ? hostNow : round(hostNow - car.clock * 2);
          const arrival = car.id === "p0" ? hostNow : round(hostNow + from(10, 80));
          const row = [car.id, stamp, arrival, round(from(-1, 1)), car.s, car.speed, round(car.speed * 3.6), chance(0.05) ? 0.8 : 0, car.s, said.dist, (car.inPit ? 1 : 0) + (car.off > 0 ? 2 : 0)] as const;
          const hears = host();
          if (hears.race.stewardHost) {
            hears.race.stewardIngest(
              car.id,
              { timestampMs: stamp, pos: [row[3], 0, car.s], quat: [0, 0, 0, 1], linVel: [0, 0, car.speed], angVel: [0, 0, 0], speedKmh: row[6], brake: row[7], throttle: 0.5, trackS: car.s, race: { id: start.id, dist: said.dist }, pit: car.inPit, off: car.off > 0 },
              arrival,
            );
            if (hears === car) own = row;
            else hears.events.push(["hear", ...row]);
          }
        }
        if (!car.kept && car.id === "p0" && frame.phase === "racing") {
          race.stewardTick(hostNow);
          race.directorTick(hostNow);
        }
        if (!car.kept && !car.looksOn && !race.selfRetired && frame.phase === "racing") {
          const dt = car.flaggedAt === null ? 0 : Math.max(0, Math.min(0.25, frame.raceTimeS - car.flaggedAt));
          car.flaggedAt = frame.raceTimeS;
          race.flagTick(dt, car.speed, Math.max(30, car.speed) * 3.6, !race.rejoinWaiting);
        } else if (!car.kept) car.flaggedAt = frame.raceTimeS;
      }

      if (car.log) {
        const y: number[] = [];
        if (st) {
          y.push(["lights", "racing", "finished"].indexOf(st.phase), st.lightsOn, num(st.countdownS), frame.raceTimeS, st.position, car.looksOn ? 0 : st.lap, num(st.totalLaps), num(st.timeLeftS));
          // One that isn't in the room is listed here once it is heard of; the web lists it with a made-up code
          const here = (id: string) => id === car.id || (car.late ? roster : known).some((o) => o.peerId === id) || st.standings.some((o) => o.peerId === id);
          for (const [i, q] of (st.qualifying ?? []).entries()) if (here(start.qualifying![i].peer)) y.push(q.isPlayer ? 1 : 0, num(q.lapMs));
          const f = st.rollingFormation;
          if (f) y.push(f.paceMs, STAGES.indexOf(String(f.countdown ? ["one", "two", "three"][f.countdown - 1] : f.stage)));
          for (const r of st.standings) {
            y.push(roster.findIndex((o) => o.peerId === r.peerId), letters(r.driverCode), r.lap, r.gapToLeaderS, num(r.intervalS), r.finished ? 1 : 0, r.retired ? 1 : 0, why(r.dnfReason), num(r.bestLapMs), num(r.lastLapMs), num(r.trackS), num(r.raceDistM), r.penaltyS ?? 0, r.inPit ? 1 : 0, TYRES.indexOf(r.compound ?? "soft"));
          }
          y.push(-1);
          for (const side of [st.splits?.ahead, st.splits?.behind]) y.push(num(side?.gapS), num(side?.changeS));
          // (the web leaves the flag up for one who has given up under it)
          y.push(st.blueFlag === undefined || gaveUp ? 0 : st.blueFlagWarn ? 2 : 1);
          y.push(mayOpen ? 1 : 0, mayOvertake ? 1 : 0);
          for (const m of st.raceControl ?? []) {
            if (m.id >= 100_000) {
              // A steward's or the director's, by its number, with the seconds of what follows a warning; this player's own
              const own = (race as unknown as { localFeed: { msg: unknown }[] }).localFeed.some((e) => e.msg === m);
              const call = race.allCalls().find((c) => c.n === m.id - 100_000);
              const numbers = [...(m.detail ?? "").matchAll(/\d+/g)].map(Number);
              if (own && m.text === "Back in the race") y.push(4, numbers[0] ?? 0);
              else if (own && m.kind === "warning") y.push(300, 2, 0);
              else if (own) y.push(300, m.kind === "yellow" ? 0 : m.kind === "green" ? 1 : 3, numbers[0] ?? 0);
              else y.push(200, m.id - 100_000, call?.next ? (numbers.at(-1) ?? 0) : 0);
              continue;
            }
            const said = m.id === 99_998 ? /(\d+) km/.exec(m.detail ?? "") : m.id === 99_999 ? null : /\d+/.exec(m.id === 99_997 ? m.text : (m.detail ?? ""));
            const digits = Number(said?.[1] ?? said?.[0] ?? 0);
            y.push(m.id === 99_998 ? 1 : m.id === 99_999 ? 5 : m.id === 99_997 ? (/\d/.test(m.text) ? 2 : 3) : 4, digits);
          }
          if (controlled) {
            const f = st.raceFlag;
            y.push(-10, f && f.kind !== "vsc" && f.kind !== "green" ? FLAGS.indexOf(f.kind) : NONE);
            if (f && f.kind !== "vsc" && f.kind !== "green") y.push(num(f.greenInS), f.limitKmh ?? 0, f.laps ?? 0, f.speeding ? 1 : 0);
            y.push(st.vsc ? 1 : 0);
            if (st.vsc) y.push(st.vsc.phase === "ending" ? 1 : 0, st.vsc.deltaS, st.vsc.graceS, st.vsc.speedKmh);
            y.push(st.yellow ? 1 : 0);
            // (who has given up is told nothing more in the native program)
            const serves = gaveUp ? undefined : st.toServe;
            const gives = gaveUp ? undefined : st.giveBack;
            y.push(serves ? 1 : 0);
            if (serves) y.push(serves.kind === "stop_go" ? 1 : 0, serves.seconds ?? 0, serves.lapsLeft, serves.more ?? 0);
            y.push(gives ? peerNumber(owed) : NONE, num(gives?.remainingS), num(gives?.progress));
          }
          y.push(-2, st.resultsFinal ? 1 : 0, st.resultsOfficial ? 1 : 0);
          for (const r of st.results ?? []) {
            const at = roster.findIndex((o) => o.peerId === r.id);
            if (!here(r.id)) continue;
            y.push(at, num(r.finishTimeS), num(r.gapS), r.lapsDown, r.lapsCompleted, num(r.bestLapMs), r.dnf ? 1 : 0, r.dq ? 1 : 0, why(r.dnfReason), r.penaltyS ?? 0, num(r.gridPosition));
          }
        }
        if (!car.kept) y.push(-3, said.dist, num(said.fin), num(said.laps), num(said.best), num(said.last), num(said.pen), num(said.tu), said.ret ?? 0);
        if (!car.kept) for (const p of peers) y.push(race.collisionsActiveWith(frame, p.peerId) ? 1 : 0);
        for (const { msg } of finishes.slice(finishes0)) y.push(-4, msg.timeS, msg.penaltyS, msg.laps, num(msg.bestLapMs), msg.dq ? 1 : 0, msg.tl ?? 0);
        for (const { msg } of results.slice(results0)) {
          y.push(-5, msg.final ? 1 : 0);
          for (const r of msg.rows) y.push(roster.findIndex((o) => o.peerId === r.peer), num(r.timeS), r.penaltyS, r.laps, num(r.bestLapMs), r.dnf ? 1 : 0, r.dq ? 1 : 0, r.grid);
        }
        if (controlled) {
          const all = race.allCalls();
          // All of them once more with each new one: some come late, and the list is in the order of their times
          if (all.length !== car.told) for (const c of all) y.push(-7, ...callNumbers(c));
          car.told = all.length;
          const serve = [...race.toServe().entries()].flatMap(([peer, list]) => list.map((p) => [p.n, peerNumber(peer), p.kind === "stop_go" ? 1 : 0, p.seconds, num(p.lapsLeft)]));
          for (const p of serve.sort((a, b) => a[0] - b[0])) y.push(-8, ...p);
        }
        if (goesOn !== null) y.push(-6, goesOn ? 1 : 0);
        car.log.push([hostNow, car.s, car.speed, (car.inPit ? 1 : 0) + (car.kept ? 2 : 0), TYRES.indexOf(race.compound), car.penalty, car.events, row, full ? y : hash(y), ...(own ? [own] : [])]);
      }
      car.events = [];
      // The mail
      if (controlled) post();
      for (const { from: who, msg } of finishes.slice(finishes0)) {
        if (chance(0.25) || host().gone) continue;
        const sent = chance(0.05) ? { ...msg, laps: msg.laps + pick([-1, 1]), timeS: msg.timeS * pick([0.1, 1, 2]) } : msg;
        host().events.push(["finish", who, sent]);
        const before = results.length;
        host().race.takeFinish(who, sent);
        for (const r of results.slice(before)) mail(r.msg);
      }
      for (const r of results.slice(results0)) if (r.from === car.id && !finishes.slice(finishes0).length) mail(r.msg);
      // The host has had enough
      if (car.id === "p0" && !car.kept && finished && chance(0.02)) car.kept = true;
    }
    /** Race control's calls and breaches of its flags to where they belong */
    function post() {
      for (const { from: who, msg } of breaches.splice(0)) {
        if (chance(0.1)) continue;
        host().events.push(["breach", who, msg]);
        host().race.flagCall(who, msg.why, msg.n);
      }
      for (const call of calls.splice(0))
        for (const c of field) {
          if (c.id === "p0" || c.gone) continue;
          c.race.applyStewardCall(call);
          c.events.push(["call", call, false]);
        }
    }
    /** What the race's director does now, and who reports a touch */
    function direct() {
      const race = host().race;
      if (chance(0.02)) {
        const who = pick(ids);
        const seconds = pick([5, 10, 20]);
        const action: DirectorAction = pick<DirectorAction>([
          { kind: "warning" }, { kind: "time_penalty", seconds }, { kind: "drive_through" }, { kind: "drive_through" }, { kind: "stop_go", seconds }, { kind: "stop_go", seconds },
          { kind: "pits" }, chance(0.25) ? { kind: "dq" } : { kind: "warning" },
          { kind: "clear", ...(chance(0.5) ? { n: race.allCalls().at(-1)?.n ?? 7 } : {}) }, { kind: "message", text: "Slow", ...(chance(0.5) ? { all: true as const } : {}) },
        ]);
        const done = race.directorCall(who, action) !== null;
        host().events.push(["direct", who, action, done]);
      }
      if (chance(0.012)) {
        const request: RaceFlagRequest = pick<RaceFlagRequest>([{ kind: "green" }, { kind: "green" }, { kind: "fcy", limitKmh: pick([60, 80, 100]) }, { kind: "vsc" }, { kind: "vsc" }, { kind: "red" }, chance(0.3) ? { kind: "chequered" } : { kind: "green" }]);
        const flag = race.showFlag(request);
        host().events.push(["wave", request, flag]);
        if (flag)
          for (const c of field) {
            if (c.id === "p0" || c.gone) continue;
            c.race.setRaceFlag(flag);
            c.events.push(["flag", flag]);
          }
      }
      if (chance(0.03) && race.stewardHost) {
        const who = pick(ids);
        const other = pick(ids);
        const near = field[ids.indexOf(other)];
        const car = field[ids.indexOf(who)];
        if (chance(0.7) && who !== other && !car.gone && !car.looksOn) car.s = round((((near.s - 4) % lap) + lap) % lap);
        const now = round(t * 1000 + host().clock);
        const closing = round(from(1, 14));
        race.stewardContact(who, other, now, closing, now);
        host().events.push(["touch", who, other, now, closing]);
      }
      post();
    }
    function mail(msg: ResultMessage) {
      for (const c of field) {
        if (c.id === "p0" || c.gone || chance(0.1)) continue;
        const sent = chance(0.03) ? { ...msg, id: "race-x" } : msg;
        c.race.applyResult(sent);
        c.events.push(["result", sent]);
      }
    }
    if (results.at(-1)?.msg.final) over++;
  }
}
process.stdout.write(JSON.stringify(out));
