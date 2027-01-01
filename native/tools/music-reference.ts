/**
 * What the web version's music (src/lib/audio/music-director.ts, bgm-controller.ts) plays for made-up stretches of the
 * game, and how it sounds in Chromium, for tests/music_test.cpp.
 *
 * The web's own player runs in an OfflineAudioContext that stops every STEP frames for the next frame, Math.random by
 * mulberry32. Its <audio> elements are stand-ins: their files take a made-up time to load and to seek, some can't be
 * played or run out early, and each sounds as a tone of its own, begun anew whenever it starts to sound.
 *
 * Needs /usr/bin/chromium (or CHROMIUM). From the repository's root:
 *   npx tsx native/tools/music-reference.ts
 * Writes native/tests/music_reference.json (the catalogue, the frames, the player's state) and .f32: for each scene the
 * first KEPT frames of each step, left and right. OUT=folder writes there.
 */
import { writeFileSync } from "node:fs";
import path from "node:path";
import { build } from "esbuild";
import { chromium } from "playwright-core";
import { MUSIC_TRACKS } from "@/lib/audio/music-catalog";

const RATE = 48000;
const STEP = 2048;
const KEPT = 12;
const SEED = 0x3a11c;
const BROKEN = ["figaro-overture", "goldberg-aria", "haydn-lark-allegro"];

interface Frame {
  phase: "loading" | "title" | "driving";
  race?: "lights" | "racing" | "finished";
  replaying: boolean;
  frozen: boolean;
  speed: number;
  load: number;
  show: boolean;
  showFrom: number;
  levels?: { volume: number; muted: boolean; musicMuted: boolean; menu: number; race: number; results: number };
  off?: string[];
  next?: boolean;
  /** The show's piece goes there */
  jump?: number;
  /** The piece on is this far from its end (s) */
  left?: number;
}
interface Scene {
  name: string;
  frames: Frame[];
  /** What each load or seek takes (s), in their order, over again */
  waits: number[];
}

function dice(seed: number) {
  let a = seed;
  return () => {
    a = (a + 0x6d2b79f5) | 0;
    let t = Math.imul(a ^ (a >>> 15), 1 | a);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}
const round = (x: number, by = 1e4) => Math.round(x * by) / by;

/** The game wandering between its places, faster than anyone plays */
function wander(name: string, seed: number, seconds: number, haste: number): Scene {
  const chance = dice(seed);
  const ids = MUSIC_TRACKS.map((t) => t.id);
  const frames: Frame[] = [];
  let place = "title";
  let frozen = false;
  let load = 0;
  let speed = 0;
  let showFrom = 0;
  const levels = { volume: 1, muted: false, musicMuted: false, menu: 0.8, race: 0.5, results: 0.8 };
  for (let k = 0; k < (seconds * RATE) / STEP; k++) {
    if (k > 20 && chance() < 0.022 * haste) {
      place = ["title", "title", "loading", "practice", "lights", "racing", "racing", "finished", "replay", "show"][Math.floor(10 * chance())];
      if (place === "show") showFrom = chance() < 0.5 ? 0 : 50 * chance();
      if (chance() < 0.6) speed = 0;
    }
    if (chance() < 0.015 * haste) frozen = !frozen && place !== "title";
    if (chance() < 0.05) load = chance() < 0.3 ? 0 : 1.2 * chance();
    if (chance() < 0.05) speed = chance() < 0.4 ? 0 : 60 * chance() - 5;
    showFrom += STEP / RATE;
    const f: Frame = {
      phase: place === "title" || place === "loading" ? place : "driving",
      replaying: place === "replay",
      frozen,
      speed: round(speed),
      load: round(load),
      show: place === "show",
      showFrom: round(showFrom),
    };
    if (place === "lights" || place === "racing" || place === "finished") f.race = place;
    if (place === "replay" && chance() < 0.5) f.race = "racing";
    if (k === 0) f.levels = { ...levels };
    else if (chance() < 0.01 * haste) {
      if (chance() < 0.3) levels.musicMuted = !levels.musicMuted;
      if (chance() < 0.15) levels.muted = !levels.muted;
      if (chance() < 0.4) levels.volume = round(chance());
      if (chance() < 0.4) levels.menu = chance() < 0.2 ? 0 : round(chance());
      if (chance() < 0.4) levels.race = chance() < 0.2 ? 0 : round(chance());
      if (chance() < 0.4) levels.results = chance() < 0.2 ? 0 : round(1.2 * chance());
      f.levels = { ...levels };
    }
    if (chance() < 0.008 * haste) {
      const share = chance() < 0.2 ? 0.95 : 0.3;
      f.off = ids.filter(() => chance() < share);
    }
    if (chance() < 0.012 * haste) f.next = true;
    if (chance() < 0.02) f.left = round(chance() < 0.5 ? 25 * chance() : 1.5 * chance());
    if (place === "show" && chance() < 0.03) f.jump = round(100 * chance());
    frames.push(f);
  }
  const waits = Array.from({ length: 97 }, () => round(chance() < 0.1 ? 2 + 2 * chance() : chance() < 0.2 ? 0 : 0.35 * chance()));
  return { name, frames, waits };
}

async function bundle(): Promise<string> {
  const root = process.cwd();
  const result = await build({
    stdin: {
      contents: `import { AudioBGMController } from "@/lib/audio/bgm-controller"; import { MusicDirector } from "@/lib/audio/music-director"; Object.assign(window, { AudioBGMController, MusicDirector });`,
      resolveDir: root,
      loader: "ts",
    },
    bundle: true,
    write: false,
    format: "iife",
    platform: "browser",
    tsconfig: path.join(root, "tsconfig.json"),
    banner: { js: "var process = { env: {} };" },
    logLevel: "error",
  });
  return result.outputFiles[0].text;
}

type Played = { samples: number[]; states: [number, string][]; places: number[][] };

/** In the page */
async function play(scene: Scene, ids: string[], ends: (number | null)[], lengths: number[], broken: string[], seed: number, rate: number, step: number, kept: number): Promise<Played> {
  const W = window as any;
  let a = seed;
  Math.random = () => {
    a = (a + 0x6d2b79f5) | 0;
    let t = Math.imul(a ^ (a >>> 15), 1 | a);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
  const ctx = new OfflineAudioContext(2, scene.frames.length * step, rate) as any;
  Object.defineProperty(ctx, "state", { get: () => "running" });
  const tones = ids.map((_, i) => {
    const buffer = ctx.createBuffer(2, 7680, rate) as AudioBuffer;
    for (const side of [0, 1]) {
      const d = buffer.getChannelData(side);
      for (let f = 0; f < d.length; f++) d[f] = 0.4 * Math.sin((2 * Math.PI * f * (20 + 7 * i + 31 * side)) / 7680);
    }
    return buffer;
  });
  let now = 0;
  let asked = 0;
  const elements: Fake[] = [];
  class Fake {
    preload = "";
    crossOrigin = "";
    paused = true;
    readyState = 1;
    seeking = false;
    at = 0;
    busyUntil = -1;
    busy = false;
    url: string | null = null;
    index = -1;
    plays: { yes: () => void; no: (e: unknown) => void }[] = [];
    heard: AudioBufferSourceNode | null = null;
    into: GainNode | null = null;
    on: Record<string, { fn: () => void; once: boolean }[]> = {};
    constructor() {
      elements.push(this);
    }
    wait() {
      this.busyUntil = Math.max(this.busyUntil, now + scene.waits[asked++ % scene.waits.length]);
      this.busy = true;
    }
    get duration() {
      return this.index < 0 ? NaN : lengths[this.index];
    }
    get src() {
      return this.url ?? "";
    }
    set src(url: string) {
      this.abort();
      this.url = url;
      this.index = url.startsWith("data:") ? -1 : ids.indexOf(url.replace(/^.*\//, "").replace(/\.mp3.*$/, ""));
      this.paused = true;
      this.seeking = false;
      this.at = 0;
      this.busyUntil = -1;
      this.busy = false;
      if (this.index >= 0) this.wait();
    }
    get currentTime() {
      return this.at;
    }
    set currentTime(t: number) {
      this.at = t;
      this.seeking = true;
      this.wait();
    }
    getAttribute() {
      return this.url;
    }
    abort() {
      for (const p of this.plays.splice(0)) p.no(new DOMException("newer", "AbortError"));
    }
    play() {
      this.paused = false;
      if (!this.busy) return Promise.resolve();
      return new Promise<void>((yes, no) => this.plays.push({ yes, no }));
    }
    pause() {
      this.paused = true;
      this.abort();
    }
    addEventListener(type: string, fn: () => void, how?: { once?: boolean }) {
      (this.on[type] ??= []).push({ fn, once: how?.once === true });
    }
    fire(type: string) {
      const all = this.on[type] ?? [];
      this.on[type] = all.filter((l) => !l.once);
      for (const l of all) l.fn();
    }
  }
  W.Audio = Fake;
  W.AudioContext = function () {
    return ctx;
  };
  ctx.createMediaElementSource = (el: Fake) => (el.into = ctx.createGain());
  const timers = new Map<number, { at: number; fn: () => void }>();
  let last = 0;
  W.setTimeout = (fn: () => void, ms: number) => (timers.set(++last, { at: now + ms / 1000, fn }), last);
  W.clearTimeout = (id: number) => timers.delete(id);
  console.warn = () => {};
  const settle = async () => {
    for (let i = 0; i < 12; i++) await Promise.resolve();
  };

  const music = new W.AudioBGMController();
  const director = new W.MusicDirector();
  music.setLevels(scene.frames[0].levels);
  music.unlock();
  await settle();
  // Chromium holds a value only while something moves it (as Web Audio says): a ramp begun later then counts from the
  // end of the last one, and the web's volume and pause jump instead of easing. Here they ease, as its code means to
  AudioParam.prototype.cancelAndHoldAtTime = function (this: AudioParam, t: number) {
    this.cancelScheduledValues(t);
    return this.setValueAtTime(music.valueAt(this, t), t);
  };
  const states: [number, string][] = [];
  const places: number[][] = [];
  const name = (id: string | undefined | null) => (id ? ids.indexOf(id) : -1);
  const frame = async (k: number) => {
    const f = scene.frames[k];
    now = (k * step) / rate;
    const passed = k ? step / rate : 0;
    const out: Fake[] = [];
    for (const el of elements) {
      if (el.paused || el.busy || el.index < 0) continue;
      el.at += passed;
      if (el.at < el.duration) continue;
      el.at = el.duration;
      el.paused = true;
      out.push(el);
    }
    for (const el of elements) {
      if (!el.busy || el.busyUntil > now) continue;
      el.busy = el.seeking = false;
      if (el.index >= 0 && broken.includes(ids[el.index])) {
        const plays = el.plays.splice(0);
        el.fire("error");
        for (const p of plays) p.no(new DOMException("can't be played", "NotSupportedError"));
      } else {
        el.fire("seeked");
        for (const p of el.plays.splice(0)) p.yes();
      }
      await settle();
    }
    for (const [id, t] of [...timers]) {
      if (t.at > now || !timers.has(id)) continue;
      timers.delete(id);
      t.fn();
      await settle();
    }
    for (const el of elements) {
      if (out.includes(el)) el.fire("ended");
      else if (!el.busy && !el.paused) el.fire("timeupdate");
    }
    await settle();
    if (f.levels) music.setLevels(f.levels), await settle();
    if (f.off) music.setDisabled(new Set(f.off)), await settle();
    if (f.next) music.playNextInPool(), await settle();
    if (f.jump !== undefined) music.jumpShow(f.jump), await settle();
    music.setCue(
      director.cue({ phase: f.phase, racePhase: f.race, replaying: f.replaying, frozen: f.frozen, speedMs: f.speed, engineLoad: f.load, show: f.show, showFromS: f.showFrom }),
    );
    await settle();
    if (f.left !== undefined) {
      const el = elements[music.active];
      if (el.index >= 0 && !el.busy) el.at = (ends[el.index] ?? el.duration) - f.left;
    }
    for (const el of elements) {
      const sounds = !el.paused && !el.busy && el.index >= 0;
      // (A file's sound begins anew with each start and each other file)
      if (el.heard && (!sounds || (el.heard as any).of !== el.index)) {
        el.heard.stop(now);
        el.heard = null;
      }
      if (!el.heard && sounds) {
        el.heard = ctx.createBufferSource() as AudioBufferSourceNode;
        (el.heard as any).of = el.index;
        el.heard.buffer = tones[el.index];
        el.heard.loop = true;
        el.heard.connect(el.into!);
        el.heard.start(now);
      }
    }
    const state = JSON.stringify([
      music.playing ? ["menu", "race", "results", "show"].indexOf(music.playing) : -1,
      music.active,
      name(music.current?.id),
      music.current?.seq ?? 0,
      music.showPositionS() !== null,
      ...["menu", "race", "results", "show"].map((p) => music.canPlay(p)),
      ...music.decks.map((d: any) => [name(d.track?.id), d.el.paused, d.el.busy, d.leaving, d.armed !== null, d.ready, d.started]),
    ]);
    if (!states.length || states[states.length - 1][1] !== state) states.push([k, state]);
    const cut = (x: number) => Math.round(x * 1e9) / 1e9;
    if (k % 4 === 0) places.push([k, ...music.decks.map((d: any) => cut(d.el.at)), ...music.decks.map((d: any) => cut(music.gainOf(d)))]);
  };
  await frame(0);
  for (let k = 1; k < scene.frames.length; k++) {
    void ctx.suspend((k * step) / rate).then(async () => {
      await frame(k);
      void ctx.resume();
    });
  }
  const data = (await ctx.startRendering()) as AudioBuffer;
  const [l, r] = [data.getChannelData(0), data.getChannelData(1)];
  const samples: number[] = [];
  for (let k = 0; k < scene.frames.length; k++) for (let i = 0; i < kept; i++) samples.push(l[k * step + i], r[k * step + i]);
  return { samples, states, places };
}

async function main() {
  const code = await bundle();
  const browser = await chromium.launch({ executablePath: process.env.CHROMIUM ?? "/usr/bin/chromium" });
  const all = [1, 2, 3, 4, 5, 6].map((i) => wander(`the game ${i}`, 91 * i, 60, i < 4 ? 1 : i < 6 ? 3 : 0.3));
  const ids = MUSIC_TRACKS.map((t) => t.id);
  const ends = MUSIC_TRACKS.map((t) => t.endS ?? null);
  // Some files end before the music's measured end
  const lengths = MUSIC_TRACKS.map((t, i) => (t.endS === undefined ? 200 + i : i % 5 === 1 ? round(t.endS - 0.1) : round(t.endS + 2)));
  const parts = await Promise.all(
    all.map(async (scene) => {
      const page = await browser.newPage();
      await page.addScriptTag({ content: code });
      const got = (await page.evaluate(
        `var __name = (f) => f; (${play.toString()})(${[scene, ids, ends, lengths, BROKEN, SEED, RATE, STEP, KEPT].map((x) => JSON.stringify(x)).join(", ")})`,
      )) as Played;
      console.error(`${scene.name}: ${scene.frames.length} frames, ${got.states.length} states, loudest ${got.samples.reduce((m, x) => Math.max(m, Math.abs(x)), 0)}`);
      return got;
    }),
  );
  const version = browser.version();
  await browser.close();
  const out = process.env.OUT ?? "native/tests";
  const scenes = all.map((s, i) => ({ ...s, states: parts[i].states.map(([k, t]) => [k, JSON.parse(t)]), places: parts[i].places }));
  writeFileSync(`${out}/music_reference.json`, `${JSON.stringify({ chromium: version, sampleRate: RATE, step: STEP, kept: KEPT, seed: SEED, tracks: MUSIC_TRACKS, lengths, broken: BROKEN, scenes })}\n`);
  writeFileSync(`${out}/music_reference.f32`, Buffer.concat(parts.map((p) => Buffer.from(Float32Array.from(p.samples).buffer))));
}

main().catch((error) => {
  console.error(error);
  process.exit(1);
});
