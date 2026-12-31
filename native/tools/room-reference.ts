/**
 * Rooms played by several of the web version's MultiplayerSyncManagers on a made-up network: hosts who change their minds,
 * guests who come, go, watch, qualify, race and send what they shouldn't. Of each player what they heard, did and sent, for
 * `tests/room_test.cpp` to go through again. From the repository's root:
 *
 *   npx tsx native/tools/room-reference.ts > native/tests/room_reference.json
 *
 * WIDE=1: many more (LCD_ROOM_REFERENCE=FILE)
 */
import type * as Sync from "../../src/lib/sim/multiplayer-sync";

const wide = Boolean(process.env.WIDE);
const rngOf = (seed: number) => () => {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const hex = (b: ArrayBuffer | Uint8Array) => Buffer.from(b instanceof Uint8Array ? b : new Uint8Array(b)).toString("hex");

// What the managers find round them: their own chance, timers and storage, each kept apart
let cur: Client | null = null;
let theirChance = rngOf(1);
Math.random = () => {
  const x = theirChance();
  cur?.draws.push(x);
  return x;
};
const g = globalThis as unknown as Record<string, unknown>;
g.BroadcastChannel = undefined;
g.setTimeout = (fn: () => void, ms: number) => {
  const id = { at: cur!.now + ms, fn };
  cur!.timers.push(id);
  return id;
};
g.clearTimeout = (id: unknown) => {
  if (cur) cur.timers = cur.timers.filter((t) => t !== id);
};
Object.defineProperty(globalThis, "localStorage", {
  configurable: true,
  get: () => cur?.store ?? null,
});

const OPEN = 1;
interface Channel {
  readyState: string;
  send(d: unknown): void;
  close(): void;
  onopen: (() => void) | null;
  onclose: (() => void) | null;
  onmessage: ((e: { data: unknown }) => void) | null;
}
/* eslint-disable @typescript-eslint/no-explicit-any */
type Inside = any;
type Raw = Record<string, any>;

let net: Net;
class Client {
  mgr!: Inside;
  now = 0;
  draws: number[] = [];
  outs: [string, number][] = [];
  news: unknown[][] = [];
  timers: { at: number; fn: () => void }[] = [];
  store: { getItem(k: string): string | null; setItem(k: string, v: string): void };
  kept: string | null = null;
  log: unknown[][] = [];
  links = new Map<string, { other: Client; otherLink: string; ctl: Channel; dc: Channel }>();
  car = { vehicle: "lc26" as string | undefined, track: "test_pad", name: "", code: "", color: "#112233" };
  best: number | null = null;
  constructor(
    readonly id: string,
    readonly number: number,
    readonly offset: number,
  ) {
    this.store = { getItem: (k) => (k.includes("room-config") ? this.kept : null), setItem: (k, v) => void (k.includes("room-config") && (this.kept = v)) };
  }
  /** Something happens to it: what it does then is written down */
  happens(kind: string, args: unknown[], fn: () => unknown): void {
    const before = cur;
    cur = this;
    this.now = Math.round((net.t + this.offset) * 1000) / 1000;
    this.draws = [];
    this.outs = [];
    this.news = [];
    for (const due of this.timers.filter((t) => t.at <= this.now).sort((a, b) => a.at - b.at)) {
      this.timers = this.timers.filter((t) => t !== due);
      due.fn();
    }
    const result = fn();
    const m = this.mgr;
    this.log.push([
      this.now, kind, args, this.draws, this.outs, this.news,
      [m.lobby ? net.word(JSON.stringify(m.lobby)) : -1, m.activeRace?.id ?? null, m.activeQualifying?.id ?? null, m.hostNowMs(this.now), m.clockSynced, m.watching, m.isDirector, m.viewDelayMs, m.isHost],
      result ?? null,
    ]);
    cur = before;
  }
}

class Net {
  t = 0;
  queue: { t: number; n: number; fn: () => void }[] = [];
  n = 0;
  words: string[] = [];
  index = new Map<string, number>();
  clients: Client[] = [];
  relay = false;
  constructor(readonly rng: () => number, readonly trip: number, readonly loss: number) {}
  word(s: string): number {
    let i = this.index.get(s);
    if (i === undefined) this.index.set(s, (i = this.words.push(s) - 1));
    return i;
  }
  at(t: number, fn: () => void): void {
    const e = { t, n: this.n++, fn };
    let i = this.queue.length;
    while (i > 0 && this.queue[i - 1].t > t) i--;
    this.queue.splice(i, 0, e);
  }
  run(until: number): void {
    while (this.queue.length > 0 && this.queue[0].t <= until) {
      const e = this.queue.shift()!;
      this.t = e.t;
      e.fn();
    }
  }
}

const NAMES = ["Éric", "Apex Falcon 27", "山田 太郎", "Alain Prost", "Alan Prost", "Bob", "Zoë K.", "Max", "Ann Lee"];
const CARS = ["lc26", "lc25", "amg-gt3", "lc-lmdh", "vw-scirocco-gtx", undefined];
const TRACKS_USED = ["test_pad", "monza", "goodwood", "no_such_circuit"];

async function main() {
  const { MultiplayerSyncManager, sanitizePacket } = (await import("../../src/lib/sim/multiplayer-sync")) as typeof Sync;
  const wire = await import("../../src/lib/net/wire");
  const { decodeState, encodeBundles, encodeState, stateInfoJson, StateInfoMemory } = await import("../../src/lib/net/state-codec");
  const { TRACKS } = await import("../../src/lib/track-registry");
  const { carPhysicsVersion } = await import("../../src/lib/sim/lap-types");
  const { gridSlotsOf } = await import("../../src/lib/net/grid-slots");
  const SIM = carPhysicsVersion("lc26");

  const play = (name: string, seed: number, players: number, seconds: number, fps: number, opts: { calm?: boolean; relay?: boolean; kept?: string } = {}) => {
    const rng = rngOf(seed);
    theirChance = rngOf(seed + 5000);
    const int = (lo: number, hi: number) => Math.floor(lo + rng() * (hi - lo + 1));
    const one = <T>(xs: readonly T[]): T => xs[int(0, xs.length - 1)];
    net = new Net(rng, 10 + rng() * 80, rng() * 0.1);
    const mine = net;
    const trip = () => net.trip * (0.8 + rng() * 0.5);

    const channel = (from: Client, link: string, kind: "ctl" | "dc"): Channel => {
      let last = 0;
      const c: Channel = {
        readyState: "open", onopen: null, onclose: null, onmessage: null,
        send(d) {
          const w = net.word(typeof d === "string" ? d : hex(d as ArrayBuffer));
          from.outs.push([link, w]);
          const l = from.links.get(link);
          if (!l) return;
          if (kind === "dc" && rng() < net.loss) return;
          const arrives = Math.max(net.t + trip(), kind === "ctl" ? last + 0.01 : 0);
          last = arrives;
          const copy = typeof d === "string" ? d : (d as ArrayBuffer).slice(0);
          net.at(arrives, () => hears(l.other, l.otherLink, kind, copy, w));
        },
        close() {
          c.readyState = "closed";
        },
      };
      return c;
    };
    const hears = (to: Client, link: string, kind: "ctl" | "dc", data: string | ArrayBuffer, w: number) => {
      const l = to.links.get(link);
      if (!l) return;
      to.happens(kind === "ctl" ? "message" : "states", [link, w], () => void l[kind].onmessage?.({ data }));
    };
    const cut = (c: Client, link: string) => {
      const l = c.links.get(link);
      if (!l) return;
      c.links.delete(link);
      const dc = l.dc;
      if (dc.onclose)
        c.happens("unlinked", [link], () => {
          dc.readyState = l.ctl.readyState = "closed";
          const down = dc.onclose!;
          if (!c.mgr.isHost) c.mgr.signalingWs = null;
          down();
        });
    };
    const linkUp = (c: Client, link: string, other: Client, otherLink: string) => {
      const l = { other, otherLink, ctl: channel(c, link, "ctl"), dc: channel(c, link, "dc") };
      c.links.set(link, l);
      c.happens("linked", [link], () => {
        const pc = {
          onconnectionstatechange: null,
          close() {
            c.outs.push(["drop", net.word(link)]);
            if (c.links.get(link) === l) {
              c.links.delete(link);
              net.at(net.t + trip(), () => cut(other, otherLink));
            }
          },
        };
        const entry = { remoteId: link, pc, dc: l.dc, ctl: l.ctl };
        c.mgr.rtcPeers.set(link, entry);
        c.mgr.bindDataChannel(link, l.dc);
        c.mgr.bindControlChannel(entry, l.ctl);
        l.ctl.onopen!();
      });
    };
    const socket = (c: Client) => ({
      readyState: OPEN,
      close() {
        this.readyState = 3;
      },
      send(d: string | ArrayBuffer) {
        const w = net.word(typeof d === "string" ? d : hex(d));
        c.outs.push(["server", w]);
        if (typeof d !== "string") {
          const copy = d.slice(0);
          for (const o of net.clients)
            if (o !== c && net.relay)
              net.at(net.t + trip(), () => {
                if (o.mgr.signalingWs?.readyState !== OPEN) return;
                const b = encodeBundles([new Uint8Array(copy)])[0];
                o.happens("server states", [net.word(hex(b))], () => o.mgr.takeServerStates(b));
              });
          return;
        }
        const m = JSON.parse(d);
        if (m.ctl)
          for (const o of net.clients)
            if (o !== c && (!m.to || o.id === m.to))
              net.at(net.t + trip(), () => {
                if (o.mgr.signalingWs?.readyState === OPEN) o.happens("server", [w], () => void o.mgr.takeRoomServerRelay(m));
              });
      },
    });
    /** As the managers' own closures do */
    const serverSays = (c: Client, m: Raw) => {
      if (c.mgr.signalingWs?.readyState !== OPEN) return;
      const x = c.mgr;
      c.happens("server", [net.word(JSON.stringify(m))], () => {
        if (x.takeRoomServerRelay(m)) return;
        if (m.t === "welcome") {
          if (!x.isHost && m.settings) {
            const s = wire.sanitizeLobbySettings(m.settings);
            if (wire.isVehicleRestricted(s)) x.onRoomCarRule({ carClass: s.carClass, vehicle: s.vehicle }, s.trackId);
          }
          x.sendRoomServer({ t: "join", peerId: x.localPeerId, ...(x.localVehicle ? { vehicle: x.localVehicle } : {}) });
          if (x.isHost) x.sendRoomServer({ t: "settings", settings: x.lobbySettings });
        } else if (m.t === "error") {
          const s = wire.sanitizeLobbySettings({ carClass: m.carClass, vehicle: m.vehicle });
          x.onRoomCarRule({ carClass: s.carClass, vehicle: s.vehicle }, x.lobby?.settings.trackId);
        } else if (m.t === "qualifying_update" && x.isHost && x.activeQualifying && m.sessionId === x.activeQualifying.id) {
          x.mergeQualifyingTimes(m.times);
          x.refreshQualifyingTimes();
          x.broadcastLobby();
        } else if (m.t === "phase" && x.isHost && m.phase === "racing" && x.activeQualifying) {
          if (Array.isArray(m.qualifying)) x.mergeQualifyingTimes(m.qualifying);
          x.launchRaceInternal(undefined, undefined, undefined, false);
        }
      });
    };

    const clients: Client[] = Array.from({ length: players }, (_, i) => {
      const c = new Client(`peer_${i}`, i, 5000 + rng() * 1e5);
      cur = c;
      c.mgr = new MultiplayerSyncManager({ clock: () => c.now });
      cur = null;
      c.mgr.peerIdValue = c.id;
      c.mgr.stateSendHz = 5;
      // A fault mended: a car that was let go came back for a picture if the server had just sent it
      const forget = c.mgr.peers.delete.bind(c.mgr.peers);
      c.mgr.peers.delete = (id: string) => (c.mgr.serverInbox.delete(id), forget(id));
      // Another: a room opened again forgot the stops its last one required
      const restore = c.mgr.restoreRoomConfig.bind(c.mgr);
      c.mgr.restoreRoomConfig = () => {
        restore();
        const stops = JSON.parse(c.kept ?? "null")?.settings.rules?.pitStops;
        if (stops) c.mgr.lobbySettings.rules.pitStops = stops;
      };
      // Liveries are this program's own affair
      const listed = c.mgr.lobbyAi.bind(c.mgr);
      c.mgr.lobbyAi = () => (c.mgr.activeRace && c.mgr.raceAi ? c.mgr.raceAi : listed().map(({ liveryId: _, ...rest }: Raw) => rest));
      // Another: a race started again kept the last one's computer drivers on its grid, though fewer or more were wanted by then
      const launch = c.mgr.launchRaceInternal.bind(c.mgr);
      c.mgr.launchRaceInternal = (ms: unknown, grid: string[] | undefined, ...rest: unknown[]) => {
        if (grid) {
          c.mgr.raceAi = null;
          const ai = c.mgr.lobbyAi().map((a: Raw) => a.id);
          grid = grid.filter((id) => !id.startsWith("bot_") || ai.includes(id));
          for (const id of ai) if (!grid.includes(id)) grid.push(id);
        }
        return launch(ms, grid, ...rest);
      };
      const said = (...what: unknown[]) => void c.news.push(what);
      c.mgr.onRaceStart = (s: Raw) => said("start", s.id);
      c.mgr.onRaceAbort = (id: string) => said("ended", id);
      c.mgr.onQualifyingStart = (s: Raw) => said("qualifying", s.id);
      c.mgr.onQualifyingEnd = (id: string) => said("qualified", id);
      c.mgr.onRaceFinish = (p: string, f: Raw) => said("finish", p, f.id, f.timeS);
      c.mgr.onRaceResult = (r: Raw) => said("result", r.id, r.rows.length);
      c.mgr.onSteward = (m: Raw) => said("call", m.id, m.call.n);
      c.mgr.onContactReport = (p: string, m: Raw) => said("touch", p, m.other);
      c.mgr.onDirectorCall = (p: string, m: Raw) => said("order", p, m.peer);
      c.mgr.onFlagRequest = (p: string, m: Raw) => said("flag", p, m.flag.kind);
      c.mgr.onFlagPenalty = (p: string, m: Raw) => said("breach", p, m.n, m.why);
      c.mgr.onRejoin = (p: string, m: Raw) => said("back", p, m.id);
      c.mgr.onRaceResume = (m: Raw) => said("record", m.id, m.car !== undefined);
      c.mgr.onRoomCarRule = (r: Raw, t?: string) => said("rule", r.carClass, r.vehicle ?? null, t ?? null);
      c.mgr.onKicked = () => said("removed");
      c.car = { vehicle: one(CARS), track: "test_pad", name: NAMES[i % NAMES.length], code: one(["HAM", "", "VER", "é1"]), color: `#${int(0, 0xffffff).toString(16).padStart(6, "0")}` };
      return c;
    });
    net.clients = clients;
    const host = clients[0];
    const guests = clients.slice(1);

    const driver = (c: Client) =>
      c.happens("driver", [c.car.name, c.car.code, c.car.color, c.car.vehicle ?? null, c.car.track], () => c.mgr.setIdentity({ name: c.car.name, code: c.car.code, color: c.car.color }, c.car.vehicle, c.car.track));
    const opens = (c: Client) => {
      const kept = c.kept;
      c.happens("host", [kept], () => {
        c.mgr.closeSignaling();
        c.mgr.setRoomRelay("direct");
        c.mgr.becomeHost();
        c.mgr.status = { ...c.mgr.status, mode: "room_host", state: "signaling", roomCode: "ABCDEF" };
        c.mgr.signalVia = "server";
        c.mgr.signalingWs = socket(c);
      });
      serverSays(c, { t: "welcome", ...(net.relay ? { relay: "server" } : {}) });
    };
    const leaves = (c: Client) => {
      const links = [...c.links.entries()];
      c.links.clear();
      c.happens("leave", [], () => {
        c.mgr.closeSignaling();
        c.mgr.becomeGuest();
        c.mgr.status = { ...c.mgr.status, mode: "local", state: "idle", roomCode: "" };
      });
      for (const [, l] of links) net.at(net.t + trip(), () => cut(l.other, l.otherLink));
    };
    let hosted = 0;
    const joins = (c: Client) => {
      c.happens("join", [], () => {
        c.mgr.closeSignaling();
        c.mgr.becomeGuest();
        c.mgr.status = { ...c.mgr.status, mode: "room_guest", state: "signaling", roomCode: "ABCDEF" };
        c.mgr.signalVia = "server";
        c.mgr.signalingWs = socket(c);
      });
      serverSays(c, { t: "welcome", settings: JSON.parse(JSON.stringify(host.mgr.lobbySettings)), ...(net.relay ? { relay: "server" } : {}) });
      const link = `room_guest_${(++hosted * 4097 + seed).toString(16).padStart(12, "0")}`;
      net.at(net.t + 2 * net.trip, () => {
        // Who has gone meanwhile links up with nobody, and the other loses the link again
        const [here, there] = [host.mgr.status.mode === "room_host", c.mgr.status.mode === "room_guest"];
        if (here) linkUp(host, link, c, "room_host");
        if (there) linkUp(c, "room_host", host, link);
        if (here && !there) net.at(net.t + trip(), () => cut(host, link));
        if (there && !here) net.at(net.t + trip(), () => cut(c, "room_host"));
      });
    };
    driver(host);
    if (opts.kept) host.kept = opts.kept;
    opens(host);
    guests.forEach((c, i) => net.at(200 + i * (opts.calm ? 300 : rng() * 5000), () => (driver(c), joins(c))));

    // ---- Their pictures ----
    const memory = new StateInfoMemory();
    for (const c of clients) {
      const [speed, turn] = [10 + rng() * 50, rng() * 6];
      let still = false;
      const frame = () => {
        const s = net.t / 1000;
        if (rng() < 0.02) still = !still;
        const v = still ? 0 : speed;
        const m = c.mgr;
        const id = m.activeRace?.id ?? m.activeQualifying?.id;
        const raw = {
          peerId: c.id, driverCode: "AAA", teamColorHex: c.car.color, name: c.car.name, trackId: c.car.track, vehicle: rng() < 0.97 ? c.car.vehicle : undefined, timestampMs: 0, seq: 0,
          pos: [s * v, 1, 40 * c.number], quat: [0, Math.sin(turn), 0, Math.cos(turn)], linVel: [v, 0, 0], angVel: [0, 0, 0], steerAngle: still ? 0 : 0.1, throttle: still ? 0 : 0.5, brake: 0, wheelRPMs: [v, v, v, v],
          trackS: s, speedKmh: v * 3.6, ...(id ? { race: { id, dist: s * v, fin: m.activeRace && still && c.number % 2 ? 90 : null, best: c.best } } : {}),
        } as unknown as Sync.NetworkVehiclePacket;
        const bytes = encodeState(raw, stateInfoJson(raw));
        const d = decodeState(bytes, memory);
        const own = rng() < 0.97 ? sanitizePacket(d.ok ? d.packet : null) : null;
        // The cars of the computer's drivers, and one that no lobby lists
        const bots = m.isHost && m.activeRace && rng() < 0.98
          ? [...m.activeRace.grid.filter((x: string) => x.startsWith("bot_")), "bot_9"].slice(0, rng() < 0.9 ? 7 : 1).map((x: string, i: number) => ({ ...raw, peerId: x, driverCode: "BOT", name: x, vehicle: c.car.vehicle, pos: [s * 20, 1, -30 * i], hz: i === 1 && still ? true : undefined, race: { id: m.activeRace.id, dist: Math.round(s * 20), fin: null, best: null, last: null } }) as unknown as Sync.NetworkVehiclePacket)
          : [];
        const sent = bots.map((b: Sync.NetworkVehiclePacket) => net.word(hex(encodeState(b, stateInfoJson(b)))));
        c.happens("frame", [own ? net.word(hex(bytes)) : -1, sent], () => {
          const drawn = m.update(c.now, own) as { peerId: string; position: { x: number }; name?: string }[];
          if (bots.length > 0) m.publishBots(c.now, bots);
          return [drawn.map((p) => [p.peerId, p.position.x, p.name ?? null]), m.getPeerStats().map((p: Raw) => [p.peerId, p.name, p.code, p.rttMs, p.lossPct, p.jitterMs, p.relayed])];
        });
        net.at(net.t + 1000 / fps + rng() * 20, frame);
      };
      net.at(rng() * 200, frame);
    }

    // ---- What they are up to ----
    const settings = () => {
      const p: Raw = {};
      const some = (k: string, f: () => unknown) => rng() < 0.3 && (p[k] = f());
      some("laps", () => int(0, 120));
      some("raceMinutes", () => one([5, 10, 30, undefined, 4]));
      some("collisions", () => one(["on", "ghost_lap1", "off", "protected"]));
      some("carClass", () => one(["any", "any", "f1", "gt3", "hypercar", "stock"]));
      some("vehicle", () => one([undefined, undefined, undefined, "lc26"]));
      some("startType", () => one(["standing", "rolling"]));
      some("manualStart", () => rng() < 0.5);
      some("gridOrder", () => one(["qualifying", "reverse", "random"]));
      some("qualifyingMinutes", () => one([0, 0, 3, 5]));
      some("watchDelayS", () => one([undefined, 15, 30]));
      some("weather", () => one(["clear", "light_rain", undefined]));
      some("timeOfDay", () => one(["dusk", undefined]));
      some("timeScale", () => one([0, 15, undefined]));
      some("rules", () => ({ preset: "auto", trackLimits: one(["auto", "off"]), penalties: rng() < 0.5, damage: one(["off", "full"]), stewards: rng() < 0.5, racingLine: one(["player", "zones"]), ...(rng() < 0.5 ? { pitStops: 1 } : {}) }));
      some("aiDrivers", () => one([0, 1, 2, 3, 6, undefined]));
      some("aiSkill", () => one([0, 70, 100, undefined]));
      if (rng() < 0.1) p.trackId = one(TRACKS_USED);
      return p;
    };
    const settle = (p: Raw) => {
      const all = { ...host.mgr.lobbySettings, ...p };
      host.happens("settle", [JSON.stringify(all), p.startType !== undefined], () => (host.mgr.setLobbySettings(p), host.kept));
    };
    const race = () => host.mgr.activeRace?.id ?? "none";
    const finish = (c: Client) => {
      const m = { type: "finish", id: c.mgr.activeRace?.id ?? "x", timeS: Math.round(rng() * 1e5) / 1e3, penaltyS: 0, laps: 5, bestLapMs: 81000 };
      const s = wire.sanitizeControl(m)!;
      c.happens("finish", [JSON.stringify(s)], () => c.mgr.sendRaceFinish(s));
    };
    const contact = (c: Client) => {
      const s = wire.sanitizeControl({ type: "contact", id: c.mgr.activeRace?.id ?? "x", other: one(clients).id, t: Math.round(net.t), closing: 5.5 })!;
      c.happens("touch", [JSON.stringify(s)], () => c.mgr.sendContact(s));
    };
    const lap = (c: Client) => {
      c.best = one([9000, 80000 + Math.floor(rng() * 9e6) / 1e3, 80000 + Math.floor(rng() * 9e6) / 1e3]);
      const best = c.best;
      c.happens("lap", [best], () => c.mgr.reportQualifyingLap(best));
      if (c.best < 10000) c.best = null;
    };
    const change = (c: Client) => {
      if (rng() < 0.5) c.car.vehicle = one(CARS);
      if (rng() < 0.3) c.car.track = one(TRACKS_USED);
      if (rng() < 0.3) c.car.name = one(NAMES);
      driver(c);
    };
    const hostDoes: [number, () => void][] = [
      [5, () => settle(settings())],
      [4, () => host.happens("start", [], () => void host.mgr.startSession())],
      [1, () => host.happens("call off", [], () => host.mgr.cancelStart())],
      [2, () => host.happens("race", [], () => void host.mgr.startRace())],
      [1, () => host.happens("qualify", [], () => void host.mgr.startQualifying())],
      [1.5, () => host.happens("end", [], () => host.mgr.abortRace())],
      [1, () => {
        const grid = rng() < 0.5 ? undefined : clients.map((c) => c.id).sort(() => rng() - 0.5).slice(int(0, 3));
        host.happens("restart", [grid ?? null], () => void host.mgr.restartRace(grid));
      }],
      [0.6, () => {
        const who = one(clients).id;
        host.happens("kick", [who], () => host.mgr.kickPeer(who));
      }],
      [2, () => {
        const [who, on] = [one(clients).id, rng() < 0.7];
        host.happens("director", [who, on], () => host.mgr.setDirector(who, on));
      }],
      [1, () => {
        const f = { id: rng() < 0.8 ? race() : "old", kind: one(["fcy", "green", "red"]), n: int(1, 9), atS: 12.5, limitKmh: 60 } as Raw;
        if (f.kind !== "fcy") delete f.limitKmh;
        host.happens("raise", [JSON.stringify(f)], () => host.mgr.setRaceFlag(f));
      }],
      [1, () => {
        const r = wire.sanitizeControl({ type: "result", id: race(), final: true, rows: clients.map((c, i) => ({ peer: c.id, position: i + 1, timeS: 90, penaltyS: 0, laps: 5, bestLapMs: 81000, dnf: false, grid: i + 1 })) })!;
        host.happens("result", [JSON.stringify(r)], () => host.mgr.sendRaceResult(r));
      }],
      [1, () => {
        const to = rng() < 0.4 ? one(guests).id : undefined;
        const m = wire.sanitizeControl({ type: "steward", id: race(), call: { n: int(1, 9), kind: "warning", reason: "contact", peer: one(clients).id, atS: 5 } })!;
        host.happens("call", [JSON.stringify(m), to ?? null], () => host.mgr.sendSteward(m, to));
      }],
      [1, () => {
        const [to, car] = [one(guests).id, rng() < 0.7];
        const r = wire.sanitizeControl({ type: "resume", id: race(), ...(car ? { car: { dist: 100, laps: [80000], best: 80000, pen: 0, serve: [], stops: 0 } } : {}) }) as Raw;
        host.happens("record", [to, JSON.stringify(r)], () => host.mgr.sendResume(to, r.id, r.car ?? null));
      }],
      [0.5, () => host.happens("watch", [!host.mgr.watching], () => host.mgr.setWatching(!host.mgr.watching))],
      [1, () => {
        const id = one(["bot_1", "bot_2", "bot_9", "peer_1"]);
        host.happens("computer out", [id], () => host.mgr.setRoomAiOut(id));
      }],
      [3, () => {
        const laps = Object.fromEntries(["bot_1", "bot_2", "bot_3", "bot_9", "peer_1"].filter(() => rng() < 0.7).map((x) => [x, one([85000.4, 80000 + Math.floor(rng() * 9e6) / 1e3, 5000])]));
        const id = rng() < 0.9 ? (host.mgr.activeQualifying?.id ?? "x") : "old";
        host.happens("computer laps", [id, laps], () => host.mgr.setRoomAiQualifying(id, new Map(Object.entries(laps))));
      }],
      [0.5, () => host.happens("ready", [true], () => host.mgr.setReady(true))],
      [1, () => change(host)],
      [1, () => lap(host)],
      [0.5, () => finish(host)],
      [0.5, () => contact(host)],
      [1, () => serverSays(host, { t: "qualifying_update", sessionId: host.mgr.activeQualifying?.id ?? "x", times: clients.map((c) => ({ peer: c.id, ms: one([null, 70000 + Math.floor(rng() * 20000), 5000]) })) })],
      [0.5, () => serverSays(host, { t: "phase", phase: "racing", qualifying: [{ peer: one(clients).id, ms: 75000 }] })],
      [0.4, () => (leaves(host), net.at(net.t + 1000, () => host.mgr.isHost || opens(host)))],
      [1, () => {
        const raw = { hostId: "h", players: [{ peerId: "h", name: "x" }], settings: {}, weather: { conditions: { weather: one(["clear", "drying"]), timeOfDay: "dusk", timeScale: 1, seed: int(1, 99) }, clockH: 18.5, weatherS: int(1, 999), cloud: 0.5, rain: 0.25, waterMm: 1, trackTempC: 25 } };
        const w = wire.sanitizeLobby(raw)!.weather!;
        host.happens("weather", [JSON.stringify(w)], () => void (host.mgr.weatherProvider = () => w));
      }],
    ];
    const guestDoes: [number, (c: Client) => void][] = [
      [3, (c) => { const r = rng() < 0.8; c.happens("ready", [r], () => c.mgr.setReady(r)); }],
      [2, change],
      [1, (c) => c.happens("watch", [!c.mgr.watching], () => c.mgr.setWatching(!c.mgr.watching))],
      [4, lap],
      [2, finish],
      [1, contact],
      [0.7, (c) => c.happens("leave race", [], () => c.mgr.leaveRace())],
      [2, (c) => { const [id, car] = [rng() < 0.9 ? (c.mgr.activeRace?.id ?? "x") : "old", rng() < 0.7]; c.happens("ask", [id, car], () => c.mgr.requestRejoin(id, car)); }],
      [2, (c) => { const p = one(clients).id; c.happens("order", [p], () => c.mgr.sendDirectorCall(p, { kind: "drive_through" })); }],
      [1, (c) => c.happens("flag", [], () => c.mgr.sendFlagRequest({ kind: "fcy", limitKmh: 60 }))],
      [1, (c) => c.happens("breach", [3, "fcy"], () => c.mgr.sendFlagPenalty(3, "fcy"))],
      [1, (c) => joins(c)],
      [0.4, (c) => leaves(c)],
      [0.7, (c) => { const l = c.links.get("room_host"); if (l) { const [o, k] = [l.other, l.otherLink]; cut(c, "room_host"); net.at(net.t + 50, () => cut(o, k)); } }],
      [4, (c) => forges(c)],
      [0.5, (c) => serverSays(c, { t: "error", code: "car_class_mismatch", carClass: "gt3" })],
    ];
    /** What no copy of the game would send */
    const forges = (c: Client) => {
      const l = c.links.get("room_host");
      if (!l) return;
      const hello = { type: "hello", name: c.car.name, code: "ZZZ", color: "#010203", vehicle: c.car.vehicle, trackId: "test_pad", proto: 7, sim: SIM, ai: true, aiMax: 6, timed: true };
      const env = one<unknown>([
        { ctl: { ...hello, proto: rng() < 0.3 ? 6 : 7, sim: rng() < 0.3 ? 1 : SIM }, from: c.id },
        { ctl: { ...hello, timed: false }, from: c.id },
        { ctl: { ...hello, aiMax: undefined }, from: c.id },
        { ctl: { ...hello, aiMax: int(0, 5) }, from: c.id },
        { ctl: { ...hello, ai: undefined, aiMax: undefined }, from: c.id },
        { ctl: { ...hello, timed: rng() < 0.9, watch: true }, from: c.id },
        { ctl: { type: "ready", ready: true }, from: "peer_1" },
        { ctl: { type: "ready", ready: true }, from: c.id, to: one(clients).id },
        { ctl: { type: "ping", t0: 5 }, from: c.id, to: one(clients).id },
        { ctl: { type: "pong", t0: 5, now: 7 }, from: c.id },
        { ctl: { type: "abort", id: race() }, from: c.id },
        { ctl: { type: "refuse", reason: "kicked" }, from: c.id },
        { ctl: { type: "start", start: host.mgr.activeRace }, from: c.id },
        { ctl: { type: "lobby", lobby: host.mgr.lobby }, from: c.id },
        { ctl: { type: "ready", ready: true }, from: "bot_1" },
        { ctl: { type: "quali_lap", id: host.mgr.activeQualifying?.id ?? "x", bestLapMs: 70000 }, from: c.id },
      ]);
      const text = JSON.stringify(env);
      const w = net.word(text);
      for (let i = rng() < 0.1 ? 30 : 1; i > 0; i--) net.at(net.t + 1, () => hears(l.other, l.otherLink, "ctl", text, w));
      if (rng() < 0.5) {
        // A car of somebody else's, or two at once
        const raw = { peerId: rng() < 0.5 ? "peer_1" : one(["bot_1", c.id, "peer_0"]), driverCode: "AAA", teamColorHex: "#123456", vehicle: one(["lc26", "amg-gt3", undefined]), timestampMs: net.t + 9e9, seq: 0, pos: [0, 0, 0], quat: [0, 0, 0, 1], linVel: [0, 0, 0], angVel: [0, 0, 0], steerAngle: 0, wheelRPMs: [0, 0, 0, 0], throttle: 0, brake: 0, trackS: 0, speedKmh: 0 } as unknown as Sync.NetworkVehiclePacket;
        const b = encodeState({ ...raw, timestampMs: 1 }, stateInfoJson(raw));
        const d = rng() < 0.7 ? b : encodeBundles([new Uint8Array(b), new Uint8Array(b)])[0];
        net.at(net.t + 1, () => hears(l.other, l.otherLink, "dc", d, net.word(hex(d))));
      }
    };
    /** The host by itself says things only a wrong copy would */
    const hostForges = () => {
      const c = one(guests);
      const l = c.links.get("room_host");
      if (!l) return;
      const lobby = JSON.parse(JSON.stringify(host.mgr.lobby));
      const text = JSON.stringify(
        one<unknown>([
          { ctl: { type: "lobby", lobby: { ...lobby, hostId: "peer_new", race: rng() < 0.5 ? lobby.race : null } }, from: "peer_new" },
          { ctl: { type: "lobby", lobby: { ...lobby, proto: 6 } }, from: host.id },
          { ctl: { type: "lobby", lobby: { ...lobby, ai: [{ id: "bot_1", name: "Bot", code: "BOT", color: "#111111", vehicle: "lc26" }] } }, from: host.id },
          { ctl: { type: "lobby", lobby: { ...lobby, race: null } }, from: host.id },
          { ctl: { type: "refuse", reason: "car_class", carClass: "gt3" }, from: host.id },
          { ctl: { type: "resume", id: race() }, from: host.id },
          { ctl: { type: "resume", id: race() }, from: "peer_2" },
          { ctl: { type: "pong", t0: 0, now: 7 }, from: "peer_9" },
        ]),
      );
      net.at(net.t + 1, () => hears(c, "room_host", "ctl", text, net.word(text)));
      if (rng() < 0.7) {
        const raw = { peerId: "bot_1", driverCode: "BOT", teamColorHex: "#111111", timestampMs: net.t, seq: 1, pos: [1, 0, 0], quat: [0, 0, 0, 1], linVel: [0, 0, 0], angVel: [0, 0, 0], steerAngle: 0, wheelRPMs: [0, 0, 0, 0], throttle: 0, brake: 0, trackS: 0, speedKmh: 0 } as unknown as Sync.NetworkVehiclePacket;
        const b = encodeState(raw, stateInfoJson(raw));
        net.at(net.t + 3, () => hears(c, "room_host", "dc", b, net.word(hex(b))));
      }
    };
    const pick = <T>(xs: [number, T][]): T => {
      let x = rng() * xs.reduce((a, [w]) => a + w, 0);
      for (const [w, f] of xs) if ((x -= w) < 0) return f;
      return xs[0][1];
    };
    const busy = () => {
      if (rng() < 0.45) pick(hostDoes)();
      else if (rng() < 0.05) hostForges();
      else pick(guestDoes)(one(guests));
      net.at(net.t + 50 + rng() * 1100, busy);
    };
    if (opts.calm) {
      // An evening as it should go
      net.at(4000, () => settle({ laps: 5, qualifyingMinutes: 3, gridOrder: "qualifying", aiDrivers: 2, aiSkill: 80 }));
      net.at(6000, () => host.happens("start", [], () => void host.mgr.startSession()));
      for (let i = 0; i < 12; i++) net.at(20000 + i * 9000, () => lap(clients[i % clients.length]));
      // A guest whose program stands still too long, and one that comes back
      net.at(60000, () => { const l = guests[0].links.get("room_host"); if (l) { const [o, k] = [l.other, l.otherLink]; cut(guests[0], "room_host"); net.at(net.t + 50, () => cut(o, k)); } });
      net.at(64000, () => joins(guests[0]));
      net.at(205000, () => { const id = guests[0].mgr.activeRace?.id ?? "x"; guests[0].happens("ask", [id, true], () => guests[0].mgr.requestRejoin(id, true)); });
      clients.forEach((c, i) => net.at(230000 + i * 500, () => finish(c)));
      net.at(16000, () => { const id = host.mgr.activeQualifying?.id ?? "x"; const laps = { bot_1: 91000.6, bot_2: 79000 }; host.happens("computer laps", [id, laps], () => host.mgr.setRoomAiQualifying(id, new Map(Object.entries(laps)))); });
      net.at(225000, () => host.happens("computer out", ["bot_2"], () => host.mgr.setRoomAiOut("bot_2")));
      net.at(236000, () => host.happens("end", [], () => host.mgr.abortRace()));
    } else {
      net.at(3000, busy);
    }
    if (opts.relay) {
      const flip = () => {
        net.relay = !net.relay;
        for (const c of clients) serverSays(c, { t: "relay", mode: net.relay ? "server" : "direct" });
        net.at(net.t + 12000 + rng() * 9000, flip);
      };
      net.at(8000, flip);
    }
    net.run(seconds * 1000);
    return { name, words: mine.words, players: clients.map((c) => ({ peer: c.id, log: c.log })) };
  };

  const kept = JSON.stringify({ v: 1, settings: { laps: 12, collisions: "on", carClass: "gt3", startType: "rolling", gridOrder: "reverse", raceMinutes: 10, aiDrivers: 4, aiSkill: 70, watchDelayS: 15, rules: { damage: "full" }, trackId: "monza", weather: "light_rain" }, startPicked: true });
  const plays = [
    play("a quiet evening", 1, 3, 245, wide ? 6 : 1, { calm: true }),
    play("a lively one", 2, 3, 110, 1.2),
    play("another", 3, 4, 90, 1, { kept }),
    play("a full room by the server", 4, 9, 40, 1, { relay: true }),
    play("many come and go", 5, 5, 80, 1, { kept: JSON.stringify({ settings: { laps: "x", collisions: "x", carClass: "x", qualifyingMinutes: 4 } }) }),
    play("two and a server", 6, 3, 90, 1.2, { relay: true }),
    play("two alone", 7, 2, 120, 1),
  ];
  if (wide) for (let k = 0; k < Number(process.env.PLAYS ?? 60); k++) plays.push(play(`play ${k}`, 100 + k, 2 + (k % 8), k % 7 === 0 ? 300 : 120, 3, { relay: k % 3 === 0, kept: k % 4 === 0 ? kept : undefined }));
  console.log(JSON.stringify({ physics: SIM, known: TRACKS_USED.filter((t) => TRACKS.some((x) => x.id === t)), seats: Object.fromEntries(TRACKS_USED.map((t) => [t, gridSlotsOf(t)])), plays }));
}
main().catch((e) => {
  console.error(e);
  process.exit(1);
});
