/**
 * What the web version's spotter (src/lib/sim/spotter.ts) calls, and when, for made-up moments of traffic, and what its
 * voice sounds like in Chromium, for tests/spotter_test.cpp.
 *
 * As car-sound-reference.ts plays the player's car: the web's own code in an OfflineAudioContext that stops every 768
 * frames for the next frame, Math.random by mulberry32. Its clips are made-up files, loaded before the first frame.
 *
 * Needs /usr/bin/chromium (or CHROMIUM). From the repository's root:
 *   npx tsx native/tools/spotter-reference.ts
 * Writes native/tests/spotter_reference.json (the frames, the calls) and .f32: for each scene the first KEPT frames of
 * each step. OUT=folder writes there.
 */
import { writeFileSync } from "node:fs";
import path from "node:path";
import { build } from "esbuild";
import { chromium } from "playwright-core";
import { madeUpSound, SAMPLE_RATE, wav, type BankFile } from "./made-up-bank";

const STEP = 768;
const KEPT = 48;
const SEED = 0x5b07734;
const VOICES = ["jim", "clare", "geoffrey"];
const CALLS = ["car_left", "car_right", "three_wide", "clear_left", "clear_right", "clear", "still_there", "blue_flag"];

type Four = [number, number, number, number];
type Three = [number, number, number];
/** One frame at `ms`, as uneven as pictures are; `reset` ends all before it; `blue` asks for the flag's call after it */
interface Frame {
  ms: number;
  reset?: boolean;
  blue?: number;
  p: Three;
  q: Four;
  speed: number;
  cars: Three[];
  voice: number;
  volume: number;
  radio: boolean;
}
interface Scene {
  name: string;
  frames: Frame[];
}

const round = (x: number) => Math.round(x * 1e4) / 1e4;

/** A chance of the tool's own */
function dice(seed: number) {
  let a = seed;
  return () => {
    a = (a + 0x6d2b79f5) | 0;
    let t = Math.imul(a ^ (a >>> 15), 1 | a);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

/** Cars that come up beside the player and drop back, on both sides, some just at the edges of what counts */
function traffic(name: string, seed: number, seconds: number, haste: number): Scene {
  const chance = dice(seed);
  const cars = [0, 1, 2].map((i) => ({ along: 4 + 3 * chance(), across: 1.6 + 2.2 * chance(), side: i % 2 ? -1 : 1, w: haste * (0.4 + 0.9 * chance()), phase: 6 * chance(), sway: 0.3 + 0.8 * chance() }));
  const frames: Frame[] = [];
  let voice = 0;
  let volume = 1;
  let radio = true;
  let slow = 0;
  let ms = 5000;
  for (let k = 0; k < (seconds * SAMPLE_RATE) / STEP; k++) {
    const t = (k * STEP) / SAMPLE_RATE;
    const yaw = 0.4 * t;
    const pitch = 0.15 * Math.sin(t);
    // Its heading, then its pitch
    const [sy, cy, sp, cp] = [Math.sin(yaw / 2), Math.cos(yaw / 2), Math.sin(pitch / 2), Math.cos(pitch / 2)];
    const q: Four = [cy * sp, sy * cp, -sy * sp, cy * cp];
    const p: Three = [40 * t, 3 * Math.sin(t), -12 * t];
    if (chance() < 0.004) slow = 30;
    if (chance() < 0.006) voice = Math.floor(3 * chance());
    if (chance() < 0.006) radio = chance() < 0.5;
    if (chance() < 0.006) volume = chance() < 0.2 ? 0 : 0.3 + 0.7 * chance();
    ms += 14 + 4 * chance() + (chance() < 0.003 ? 300 + 500 * chance() : 0);
    const frame: Frame = {
      ms: round(ms),
      p: p.map(round) as Three,
      q: q.map((x) => Math.round(x * 1e6) / 1e6) as Four,
      speed: round(slow-- > 0 ? 4 : -5 - 40 * chance()) * (chance() < 0.9 ? -1 : 1),
      cars: cars.map((c) => {
        const x = c.side * c.across + c.sway * Math.sin(3.1 * c.w * t);
        const z = c.along * 1.6 * Math.sin(c.w * t + c.phase);
        return [p[0] + Math.cos(yaw) * x + Math.sin(yaw) * z, p[1] + 0.2, p[2] - Math.sin(yaw) * x + Math.cos(yaw) * z].map(round) as Three;
      }),
      voice,
      volume: round(volume),
      radio,
    };
    if (chance() < 0.003) frame.reset = true;
    if (chance() < 0.004) frame.blue = chance() < 0.7 ? 0.4 : 0;
    frames.push(frame);
  }
  return { name, frames };
}

const clip = (voice: number, call: number): BankFile => ({ name: `${VOICES[voice]}/${CALLS[call]}`, frames: 21000 + 2711 * call + 1303 * voice, channels: 1, tone: 210 + 90 * call + 31 * voice, seed: 11 + 8 * voice + call, present: true });

async function bundle(): Promise<string> {
  const root = process.cwd();
  const result = await build({
    stdin: { contents: `import * as THREE from "three"; import { SpotterEngine } from "@/lib/sim/spotter"; Object.assign(window, { THREE, SpotterEngine });`, resolveDir: root, loader: "ts" },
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

/** In the page: the samples kept, and [frame, call] of each call */
async function play(scene: Scene, voices: string[], seed: number, sampleRate: number, step: number, kept: number): Promise<{ samples: number[]; calls: [number, string][] }> {
  const W = window as unknown as { THREE: any; SpotterEngine: new () => any };
  let a = seed;
  Math.random = () => {
    a = (a + 0x6d2b79f5) | 0;
    let t = Math.imul(a ^ (a >>> 15), 1 | a);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
  const ctx = new OfflineAudioContext(1, scene.frames.length * step, sampleRate);
  Object.defineProperty(ctx, "state", { get: () => "running" });
  // Every node is kept and no `onended` runs: see car-sound-reference.ts
  const alive: AudioNode[] = [];
  for (const make of ["createBufferSource", "createGain", "createBiquadFilter"] as const) {
    const original = (ctx as any)[make].bind(ctx);
    (ctx as any)[make] = (...args: unknown[]) => {
      const node = original(...args);
      alive.push(node);
      if ("onended" in node) Object.defineProperty(node, "onended", { set() {}, get: () => null });
      return node;
    };
  }
  const spotter = new W.SpotterEngine();
  const out = { context: ctx, output: ctx.destination };
  for (const voice of voices) spotter.attach(out, voice);
  for (let i = 0; i < 400 && spotter.buffers.size < 24; i++) await new Promise((r) => setTimeout(r, 25));
  if (spotter.buffers.size < 24) throw new Error(`${scene.name}: its clips never loaded`);
  const calls: [number, string][] = [];
  let at = 0;
  const say = spotter.play.bind(spotter);
  spotter.play = (key: string, ...rest: unknown[]) => {
    calls.push([at, key]);
    say(key, ...rest);
  };
  const frame = (k: number) => {
    const f = scene.frames[k];
    at = k;
    const config = { enabled: true, volume: f.volume, voice: voices[f.voice], radioFilter: f.radio };
    if (f.reset) spotter.reset();
    spotter.update(f.ms, new W.THREE.Vector3(...f.p), new W.THREE.Quaternion(...f.q), f.speed, f.cars.map((c) => ({ position: new W.THREE.Vector3(...c) })), config, out);
    if (f.blue !== undefined) spotter.say("blue_flag", config, out, f.blue);
  };
  frame(0);
  for (let k = 1; k < scene.frames.length; k++) {
    void ctx.suspend((k * step) / sampleRate).then(() => {
      frame(k);
      void ctx.resume();
    });
  }
  const data = (await ctx.startRendering()).getChannelData(0);
  const samples: number[] = [];
  for (let k = 0; k < scene.frames.length; k++) for (let i = 0; i < kept; i++) samples.push(data[k * step + i]);
  return { samples, calls };
}

async function main() {
  const code = await bundle();
  const browser = await chromium.launch({ executablePath: process.env.CHROMIUM ?? "/usr/bin/chromium" });
  const all = [1, 2, 3, 4].map((i) => traffic(`traffic ${i}`, 77 * i, 24, i % 2 ? 1 : 0.3));
  const parts = await Promise.all(
    all.map(async (scene) => {
      const page = await browser.newPage();
      await page.route("http://lc.test/**", async (route) => {
        const url = new URL(route.request().url());
        if (url.pathname === "/") return route.fulfill({ body: "<!doctype html><title>spotter</title>", contentType: "text/html" });
        const names = url.pathname.replace(/^.*\/audio\/spotter\//, "").replace(/\.wav$/, "").split("/");
        const voice = names.length > 1 ? VOICES.indexOf(names[0]) : 0;
        return route.fulfill({ body: wav(madeUpSound(clip(voice, CALLS.indexOf(names[names.length - 1])))) });
      });
      await page.goto("http://lc.test/");
      await page.addScriptTag({ content: code });
      const { samples, calls } = (await page.evaluate(`var __name = (f) => f; (${play.toString()})(${JSON.stringify(scene)}, ${JSON.stringify(VOICES)}, ${SEED}, ${SAMPLE_RATE}, ${STEP}, ${KEPT})`)) as { samples: number[]; calls: [number, string][] };
      console.error(`${scene.name}: ${scene.frames.length} frames, ${calls.length} calls (${[...new Set(calls.map((c) => c[1]))].length} kinds), loudest ${samples.reduce((m, x) => Math.max(m, Math.abs(x)), 0)}`);
      return { samples: Float32Array.from(samples), calls };
    }),
  );
  const version = browser.version();
  await browser.close();
  const out = process.env.OUT ?? "native/tests";
  const clips = VOICES.map((_, v) => CALLS.map((_, c) => clip(v, c)));
  const scenes = all.map((s, i) => ({ ...s, calls: parts[i].calls.map(([k, name]) => [k, CALLS.indexOf(name)]) }));
  writeFileSync(`${out}/spotter_reference.json`, `${JSON.stringify({ chromium: version, sampleRate: SAMPLE_RATE, step: STEP, kept: KEPT, seed: SEED, clips, scenes })}\n`);
  writeFileSync(`${out}/spotter_reference.f32`, Buffer.concat(parts.map((p) => Buffer.from(p.samples.buffer))));
}

main().catch((error) => {
  console.error(error);
  process.exit(1);
});
