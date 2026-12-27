/**
 * What the web version's menus sound like (src/lib/audio/ui-sound.ts), in Chromium, for tests/ui_sound_test.cpp: runs of
 * cues of its three recorded sets, rendered by its own `renderUiSequence` with its real files, chance from a fixed
 * seed. The code is upstream's: run it there (.work/upstream-main), not on this branch's older `src/`, which has none.
 *
 * When the last sound ends, Chromium goes from two channels to one, and its delay and wave shaper start afresh: the 20 ms
 * waiting in the delay never reach the room, some 1e-4 of its tail. The port keeps them, so here both nodes are held at
 * two channels.
 *
 * Needs /usr/bin/chromium (or CHROMIUM). From the repository's root:
 *   npx tsx native/tools/ui-sound-reference.ts
 * OUT=folder writes there. Writes native/tests/ui_sound_scenarios.json (the runs) and native/tests/ui_sound_reference.f32:
 * per run, left then right of the first KEPT frames of every STEP.
 */

import { readFileSync, writeFileSync } from "node:fs";
import path from "node:path";
import { build } from "esbuild";
import { chromium } from "playwright-core";

const SAMPLE_RATE = 48000;
const STEP = 1536;
const KEPT = 64;

interface Step {
  event: string;
  at: number;
  value?: number;
  pan?: number;
}
interface Run {
  name: string;
  set: "felt" | "desk" | "marimba";
  seed: number;
  level: number;
  /** The rate limits on, as for a held key */
  limit: boolean;
  tail: number;
  steps: Step[];
}

const list = (steps: [string, number, number?, number?][]): Step[] => steps.map(([event, at, value, pan]) => ({ event, at, value, pan }));

const RUNS: Run[] = [
  {
    name: "a menu's journey on the piano",
    set: "felt",
    seed: 1,
    level: 1,
    limit: false,
    tail: 2.6,
    steps: list([
      ["move", 0, undefined, -0.1],
      ["move", 0.2, undefined, -0.1],
      ["move", 0.4, undefined, -0.1],
      ["confirm", 0.75, undefined, -0.1],
      ["open", 1.25],
      ["move", 1.95, undefined, 0.1],
      ["tick", 2.3, 0.2, 0.15],
      ["tick", 2.42, 0.3, 0.15],
      ["tick", 2.54, 0.4, 0.15],
      ["tick", 2.66, 0.5, 0.15],
      ["tick", 2.78, 0.6, 0.15],
      ["toggleOn", 3.2, undefined, 0.15],
      ["back", 3.8],
      ["close", 4.3],
    ]),
  },
  {
    // A held arrow and a dragged slider: some dropped, the rest cut short and sinking
    name: "held keys at the desk",
    set: "desk",
    seed: 77,
    level: 0.6,
    limit: true,
    tail: 1,
    steps: [
      ...Array.from({ length: 20 }, (_, i) => ({ event: "move", at: i * 0.033, pan: 0.3 - i * 0.03 })),
      ...Array.from({ length: 24 }, (_, i) => ({ event: "tick", at: 0.9 + i * 0.02, value: i / 23, pan: 0.05 })),
      { event: "refuse", at: 1.6, pan: -0.3 },
      { event: "refuse", at: 1.7, pan: -0.3 },
      { event: "refuse", at: 1.8, pan: 0.3 },
    ],
  },
  {
    name: "every other cue on the marimba",
    set: "marimba",
    seed: 4242,
    level: 0.8,
    limit: false,
    tail: 1.5,
    steps: list([
      ["tab", 0, undefined, -0.3],
      ["toggleOff", 0.3, undefined, 0.3],
      ["refuse", 0.5],
      ["holdProgress", 0.8, 0, 0.1],
      ["holdProgress", 1.1, 1 / 3, 0.1],
      ["holdProgress", 1.4, 2 / 3, 0.1],
      ["holdProgress", 1.7, 1, 0.1],
      ["holdDone", 1.75],
      ["notify", 2.2],
      ["start", 2.6, undefined, -0.2],
    ]),
  },
  {
    // Far louder than the menus ever are: the saturation and the limiter at work
    name: "all at once on the piano",
    set: "felt",
    seed: 9,
    level: 1,
    limit: false,
    tail: 1,
    steps: ["start", "holdDone", "confirm"].flatMap((event) => Array.from({ length: 8 }, () => ({ event, at: 0 }))),
  },
];

async function bundle(): Promise<string> {
  const root = path.resolve(__dirname, "../..");
  const made = await build({
    stdin: { contents: `import { renderUiSequence } from "./src/lib/audio/ui-sound"; window.lcRender = renderUiSequence;`, resolveDir: root, loader: "ts" },
    bundle: true,
    write: false,
    format: "iife",
    target: "es2022",
    alias: { "@": path.join(root, "src") },
    define: { "process.env.NODE_ENV": '"production"', "process.env.NEXT_PUBLIC_BASE_PATH": '""' },
  });
  return made.outputFiles[0].text;
}

async function main() {
  const code = await bundle();
  const browser = await chromium.launch({ executablePath: process.env.CHROMIUM ?? "/usr/bin/chromium" });
  const parts = await Promise.all(
    RUNS.map(async (run) => {
      const page = await browser.newPage();
      await page.route("http://lc.test/**", async (route) => {
        const at = new URL(route.request().url()).pathname;
        if (at === "/") return route.fulfill({ body: "<!doctype html><title>menus</title>", contentType: "text/html" });
        try {
          return route.fulfill({ body: readFileSync(path.join("public", at)) });
        } catch {
          return route.fulfill({ status: 404, body: "" });
        }
      });
      await page.goto("http://lc.test/");
      await page.addScriptTag({ content: code });
      const samples = (await page.evaluate(
        `(async () => {
          const run = ${JSON.stringify(run)};
          // As two channels all along: see above
          for (const name of ["createDelay", "createWaveShaper"]) {
            const made = BaseAudioContext.prototype[name];
            BaseAudioContext.prototype[name] = function (...args) {
              const node = made.apply(this, args);
              node.channelCount = 2;
              node.channelCountMode = "explicit";
              return node;
            };
          }
          const made = await window.lcRender({ set: run.set, sampleRate: ${SAMPLE_RATE}, level: run.level, seed: run.seed, limit: run.limit, tail: run.tail }, run.steps);
          const out = [];
          for (let from = 0; from + ${KEPT} <= made.length; from += ${STEP})
            for (const side of [made.getChannelData(0), made.getChannelData(1)]) out.push(...side.subarray(from, from + ${KEPT}));
          return out;
        })()`,
      )) as number[];
      await page.close();
      console.error(`${run.name}: ${samples.length} samples, loudest ${samples.reduce((m, v) => Math.max(m, Math.abs(v)), 0).toFixed(3)}`);
      return Float32Array.from(samples);
    }),
  );
  const version = browser.version();
  await browser.close();
  const out = process.env.OUT ?? "native/tests";
  writeFileSync(
    `${out}/ui_sound_scenarios.json`,
    `${JSON.stringify({ chromium: version, sampleRate: SAMPLE_RATE, step: STEP, kept: KEPT, runs: RUNS.map((r, i) => ({ ...r, samples: parts[i].length })) })}\n`,
  );
  writeFileSync(`${out}/ui_sound_reference.f32`, Buffer.concat(parts.map((p) => Buffer.from(p.buffer))));
}

main().catch((error) => {
  console.error(error);
  process.exit(1);
});
