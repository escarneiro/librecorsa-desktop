/**
 * What Chromium's Web Audio plays, for `tests/sound_graph_test.cpp` to compare `audio/` with: small graphs of the
 * nodes the car's sound is made of (gain, biquad, oscillator, looped buffer, compressor), their values changed
 * over time as the web version changes them, each rendered in an OfflineAudioContext of the Chromium in
 * /usr/bin/chromium (or CHROMIUM; the stored ones are from 157.0.8103.38). Writes the graphs to
 * tests/audio_scenarios.json and what Chromium made of them to tests/audio_reference.f32: float32, one scenario after
 * the other, left and right interleaved for those with a stereo buffer or a panner and the left channel alone for the others,
 * whose two channels are the same. Also what decodeAudioData makes of an Ogg and a WAV file. From the repository's
 * root:
 *
 *   npx tsx native/tools/audio-reference.ts
 * (OUT=folder writes there, for trials)
 */
import { readFileSync, writeFileSync } from "node:fs";
import { chromium } from "playwright-core";

/** A node: `noise` is a buffer of xorshift noise played by an AudioBufferSourceNode */
type Node =
  /** `mono`: its inputs mixed down to one channel */
  | { id: string; type: "gain"; gain?: number; mono?: boolean }
  /** At `at`, as loud as it gets within `full` metres; `head`: panned by HRTF */
  | { id: string; type: "panner"; at: [number, number, number]; full: number; head?: boolean }
  | { id: string; type: "biquad"; filter: BiquadFilterType; frequency?: number; q?: number; gain?: number }
  /** `cosines` and `sines`: a wave of one's own, from its first partial on */
  | { id: string; type: "osc"; frequency?: number; shape?: "triangle"; cosines?: number[]; sines?: number[] }
  | { id: string; type: "stereo"; pan?: number }
  | {
      id: string;
      type: "noise";
      seed: number;
      frames: number;
      rate: number;
      channels: number;
      loop?: boolean;
      playbackRate?: number;
      /** Every frame this number, in place of noise */
      constant?: number;
    }
  | { id: string; type: "compressor"; threshold: number; knee: number; ratio: number; attack: number; release: number };

/**
 * On a node's param: `[node, param, "set", value, time]`, `[…, "target", value, time, tau]`, `[…, "cancel", time]`,
 * and `[…, "value", value]` (its `value =`, only late)
 */
type Event =
  | [string, string, "set", number, number]
  | [string, string, "target", number, number, number]
  | [string, string, "linear" | "exponential", number, number]
  /** A panner's model from then on */
  | [string, "model", "head" | "loudness"]
  | [string, string, "cancel", number]
  | [string, string, "value", number];

interface Scenario {
  name: string;
  seconds: number;
  /** Set by main: both channels are stored */
  stereo?: boolean;
  nodes: Node[];
  /** [from, to]; "out" is the destination, "node.param" a value the sound is added to */
  connect: [string, string][];
  events: Event[];
  /** [source, when, offset] */
  starts: [string, number, number][];
  /** [source, when] */
  stops: [string, number][];
  /** Events given while it plays, as the car gives them: before the quantum of this number is worked out */
  late?: [number, Event][];
  /** Nothing in it differs to the last bit, so the test asks for that */
  exact?: boolean;
}

const SAMPLE_RATE = 48000;

/** Numbers from -1 to 1, as the page's xorshift */
function xorshiftNumbers(seed: number) {
  let s = seed >>> 0 || 1;
  return () => {
    s ^= s << 13;
    s >>>= 0;
    s ^= s >>> 17;
    s ^= s << 5;
    s >>>= 0;
    return (s / 4294967296) * 2 - 1;
  };
}

function scenarios(): Scenario[] {
  const list: Scenario[] = [];
  const noise = (id: string, seed: number, extra: Partial<Extract<Node, { type: "noise" }>> = {}): Node => ({
    id,
    type: "noise",
    seed,
    frames: 4800,
    rate: SAMPLE_RATE,
    channels: 1,
    loop: true,
    ...extra,
  });

  list.push({
    name: "a gain set, eased and cancelled",
    seconds: 0.3,
    nodes: [{ id: "o", type: "osc", frequency: 220 }, { id: "g", type: "gain", gain: 0.2 }],
    connect: [["o", "g"], ["g", "out"]],
    events: [
      ["g", "gain", "set", 0.5, 0.01],
      ["g", "gain", "target", 0.9, 0.0503, 0.02],
      ["g", "gain", "target", 0.0, 0.1337, 0.008],
      ["g", "gain", "set", 0.7, 0.2],
      ["g", "gain", "target", 0.1, 0.21, 0.05],
      ["g", "gain", "cancel", 0.25],
      ["g", "gain", "set", 0.3, 0.27],
    ],
    starts: [["o", 0, 0]],
    stops: [],
  });

  const filters: [BiquadFilterType, number, number, number][] = [
    ["lowpass", 900, 6, 0],
    ["highpass", 2200, -3, 0],
    ["bandpass", 380, 0.9, 0],
    ["bandpass", 1450, 5.5, 0],
    ["lowshelf", 300, 1, 9],
    ["highshelf", 4000, 1, -12],
    ["peaking", 1800, 2.5, 6],
    ["notch", 1000, 4, 0],
    ["allpass", 700, 0.7, 0],
    ["lowpass", 23990, 1, 0],
    ["bandpass", 0, 1, 0],
    // At 0 Hz, the highest frequency and no Q, where Chromium's formulas give way to fixed answers
    ["lowpass", 0, 1, 0],
    ["lowpass", 24000, 1, 0],
    ["highpass", 0, 1, 0],
    ["highpass", 24000, 1, 0],
    ["bandpass", 24000, 1, 0],
    ["bandpass", 900, 0, 0],
    ["lowshelf", 0, 1, 6],
    ["lowshelf", 24000, 1, 4],
    ["highshelf", 0, 1, 5],
    ["highshelf", 24000, 1, -6],
    ["peaking", 0, 2, 6],
    ["peaking", 24000, 2, 6],
    ["peaking", 900, 0, 6],
    ["notch", 0, 1, 0],
    ["notch", 24000, 1, 0],
    ["notch", 900, 0, 0],
    ["allpass", 0, 1, 0],
    ["allpass", 24000, 1, 0],
    ["allpass", 900, 0, 0],
  ];
  filters.forEach(([filter, frequency, q, gain], i) =>
    list.push({
      name: `a ${filter} filter at ${frequency} Hz`,
      seconds: 0.08,
      nodes: [noise("n", 11 + i), { id: "f", type: "biquad", filter, frequency, q, gain }],
      connect: [["n", "f"], ["f", "out"]],
      events: [],
      starts: [["n", 0, 0]],
      stops: [],
      exact: true,
    }),
  );

  list.push({
    name: "a filter swept as the wind is",
    seconds: 0.4,
    nodes: [noise("n", 5), { id: "f", type: "biquad", filter: "bandpass", frequency: 380, q: 0.9 }],
    connect: [["n", "f"], ["f", "out"]],
    events: [
      ["f", "frequency", "target", 1600, 0.02, 0.06],
      ["f", "q", "set", 2, 0.1],
      ["f", "frequency", "set", 800, 0.2],
      ["f", "frequency", "target", 260, 0.25, 0.03],
    ],
    starts: [["n", 0, 0]],
    stops: [],
  });

  list.push({
    name: "a shelf whose gain changes",
    seconds: 0.25,
    nodes: [noise("n", 6), { id: "f", type: "biquad", filter: "highshelf", frequency: 3200, gain: 0 }],
    connect: [["n", "f"], ["f", "out"]],
    events: [
      ["f", "gain", "target", -9, 0.03, 0.04],
      ["f", "frequency", "set", 5000, 0.17],
    ],
    starts: [["n", 0, 0]],
    stops: [],
  });

  list.push({
    name: "an oscillator gliding",
    seconds: 0.3,
    nodes: [{ id: "o", type: "osc", frequency: 90 }, { id: "g", type: "gain", gain: 0.5 }],
    connect: [["o", "g"], ["g", "out"]],
    events: [
      ["o", "frequency", "target", 1400, 0.05, 0.04],
      ["o", "frequency", "set", 300, 0.2],
    ],
    starts: [["o", 0.0107, 0]],
    stops: [["o", 0.2603]],
  });

  list.push({
    name: "a loop pitched up and down",
    seconds: 0.4,
    nodes: [noise("n", 7, { frames: 1203, rate: 44100 }), { id: "g", type: "gain", gain: 0.5 }],
    connect: [["n", "g"], ["g", "out"]],
    events: [
      ["n", "playbackRate", "set", 1.37, 0.05],
      ["n", "playbackRate", "target", 0.62, 0.1, 0.05],
      ["n", "playbackRate", "set", 2.9, 0.3],
    ],
    starts: [["n", 0.00731, 0.0123]],
    stops: [["n", 0.3771]],
  });

  list.push({
    name: "a loop at its own pitch from an offset",
    seconds: 0.2,
    nodes: [noise("n", 8, { frames: 2400 })],
    connect: [["n", "out"]],
    events: [],
    starts: [["n", 0.0213, 0.0311]],
    stops: [],
  });

  list.push({
    name: "a loop started at a rate",
    seconds: 0.2,
    nodes: [noise("n", 9, { frames: 2400, playbackRate: 0.83 })],
    connect: [["n", "out"]],
    events: [],
    starts: [["n", 0.0213, 0.0311]],
    stops: [],
  });

  list.push({
    name: "a buffer played once to its end",
    seconds: 0.15,
    nodes: [noise("n", 10, { frames: 3000, loop: false, playbackRate: 1.31 })],
    connect: [["n", "out"]],
    events: [],
    starts: [["n", 0.004, 0]],
    stops: [],
  });

  // Below about 3.5 Hz Chromium reads its sine table with 3 and then 5 points
  list.push({
    name: "slow oscillators",
    seconds: 0.6,
    nodes: [
      { id: "a", type: "osc", frequency: 0.7 },
      { id: "b", type: "osc", frequency: 2.2 },
      { id: "c", type: "osc", frequency: 0.5 },
      { id: "g", type: "gain", gain: 0.3 },
    ],
    connect: [["a", "g"], ["b", "g"], ["c", "g"], ["g", "out"]],
    events: [["c", "frequency", "target", 9, 0.1, 0.15]],
    starts: [["a", 0, 0], ["b", 0.0031, 0], ["c", 0, 0]],
    stops: [],
  });

  list.push({
    name: "loops played backwards",
    seconds: 0.25,
    nodes: [
      noise("n", 21, { frames: 1700, playbackRate: -0.73 }),
      noise("m", 22, { frames: 2400, playbackRate: -1 }),
      { id: "g", type: "gain", gain: 0.5 },
    ],
    connect: [["n", "g"], ["m", "g"], ["g", "out"]],
    events: [
      ["n", "playbackRate", "set", -2.3, 0.1],
      ["m", "playbackRate", "target", 0.8, 0.12, 0.02],
    ],
    starts: [["n", 0.0021, 0.0157], ["m", 0, 0.03]],
    stops: [],
  });

  list.push({
    name: "buffers played once, forwards and backwards",
    seconds: 0.2,
    nodes: [
      noise("a", 23, { frames: 2000, loop: false }),
      noise("b", 24, { frames: 2500, loop: false, playbackRate: -0.9 }),
      noise("c", 25, { frames: 1, loop: false, playbackRate: 0.5 }),
      noise("d", 26, { frames: 3, playbackRate: 0.4 }),
      { id: "g", type: "gain", gain: 0.4 },
    ],
    connect: [["a", "g"], ["b", "g"], ["c", "g"], ["d", "g"], ["g", "out"]],
    events: [],
    starts: [["a", 0.0013, 0], ["b", 0, 0.04], ["c", 0.01, 0], ["d", 0.02, 0]],
    stops: [["d", 0.15]],
  });

  // Once their sound stops they ring on until their tail time, then fall silent
  list.push({
    name: "ringing filters left alone",
    seconds: 0.5,
    nodes: [
      noise("n", 27, { frames: 960, loop: false }),
      { id: "f", type: "biquad", filter: "bandpass", frequency: 310, q: 40 },
      { id: "l", type: "biquad", filter: "lowpass", frequency: 140, q: 18 },
      { id: "p", type: "biquad", filter: "peaking", frequency: 520, q: 25, gain: 12 },
      { id: "h", type: "biquad", filter: "highpass", frequency: 60, q: 0.3 },
      { id: "g", type: "gain", gain: 0.25 },
    ],
    connect: [["n", "f"], ["n", "l"], ["n", "p"], ["n", "h"], ["f", "g"], ["l", "g"], ["p", "g"], ["h", "g"], ["g", "out"]],
    events: [],
    starts: [["n", 0, 0]],
    stops: [],
  });

  // A gain on a steady 1 shows its own values. The car gives its params values, targets from about now and
  // cancellations as it plays, some for moments already past.
  const lateEvents = (seed: number, quanta: number, count: number): [number, Event][] => {
    const random = xorshiftNumbers(seed);
    const events: [number, Event][] = [];
    for (let k = 0; k < count; k++) {
      const quantum = 1 + Math.floor((random() * 0.5 + 0.5) * (quanta - 1));
      const now = (quantum * 128) / SAMPLE_RATE;
      const when = Math.max(0, now + Math.round(random() * 20 - 4) * 0.00071 + random() * 1e-4);
      const value = random() < 0.15 ? 0 : Math.round(random() * 3000) / 1000;
      const pick = random() * 0.5 + 0.5;
      const tau = [0.0004, 0.003, 0.02, 0.06, 0.3][Math.floor((random() * 0.5 + 0.5) * 5)];
      const event: Event =
        pick < 0.6
          ? ["g", "gain", "target", value, when, tau]
          : pick < 0.75
            ? ["g", "gain", "set", value, when]
            : pick < 0.9
              ? ["g", "gain", "value", value]
              : ["g", "gain", "cancel", when];
      events.push([quantum, event]);
    }
    return events.sort((a, b) => a[0] - b[0]);
  };
  for (const [seed, count] of [[31, 120], [32, 300], [33, 40]]) {
    list.push({
      name: `a gain's time line given late, ${count} times`,
      seconds: 0.4,
      nodes: [noise("one", 1, { frames: 128, constant: 1 }), { id: "g", type: "gain", gain: 0.5 }],
      connect: [["one", "g"], ["g", "out"]],
      events: [],
      starts: [["one", 0, 0]],
      stops: [],
      late: lateEvents(seed, Math.floor((0.4 * SAMPLE_RATE) / 128), count),
      exact: true,
    });
  }

  list.push({
    name: "stereo and mono mixed",
    seconds: 0.1,
    nodes: [
      noise("s", 12, { channels: 2, frames: 1000 }),
      noise("m", 13, { frames: 1500 }),
      { id: "g", type: "gain", gain: 0.4 },
    ],
    connect: [["s", "g"], ["m", "g"], ["g", "out"]],
    events: [],
    starts: [["s", 0, 0], ["m", 0.002, 0]],
    stops: [],
  });

  // Every range of pitch, so every table of theirs
  list.push({
    name: "triangles and a wave of one's own at any pitch",
    seconds: 0.5,
    nodes: [
      { id: "a", type: "osc", frequency: 1.1, shape: "triangle" },
      { id: "b", type: "osc", frequency: 58, shape: "triangle" },
      { id: "c", type: "osc", frequency: 20, shape: "triangle" },
      { id: "d", type: "osc", frequency: 40, cosines: [0.1, 0, 0.3, -0.2, 0.05], sines: [0.9, 0.4, 0, 0.2, -0.3] },
      { id: "e", type: "osc", frequency: 2.6, cosines: [0.5, 0.2], sines: [0, 0.7] },
      { id: "g", type: "gain", gain: 0.2 },
    ],
    connect: [["a", "g"], ["b", "g"], ["c", "g"], ["d", "g"], ["e", "g"], ["g", "out"]],
    events: [["c", "frequency", "target", 23000, 0.02, 0.1], ["d", "frequency", "target", 9000, 0.1, 0.2], ["b", "frequency", "set", -900, 0.3]],
    starts: [["a", 0, 0], ["b", 0.0021, 0], ["c", 0, 0], ["d", 0, 0], ["e", 0, 0]],
    stops: [],
  });

  for (const channels of [1, 2]) {
    list.push({
      name: `${channels === 1 ? "mono" : "stereo"} sound panned, standing and moving`,
      seconds: 0.4,
      nodes: [
        noise("n", 41, { channels, frames: 1100 }),
        noise("m", 42, { channels, frames: 900 }),
        noise("k", 43, { channels, frames: 700, loop: false }),
        { id: "p", type: "stereo", pan: -1 },
        { id: "q", type: "stereo", pan: -0.7 },
        { id: "r", type: "stereo", pan: 0.35 },
        { id: "g", type: "gain", gain: 0.4 },
      ],
      connect: [["n", "p"], ["m", "q"], ["k", "r"], ["p", "g"], ["q", "g"], ["r", "g"], ["g", "out"]],
      events: [
        ["p", "pan", "target", 1, 0.02, 0.05],
        ["p", "pan", "set", 0, 0.2],
        ["p", "pan", "target", -0.4, 0.25, 0.03],
        // (Past its limits, and while nothing sounds there)
        ["r", "pan", "target", -3, 0.005, 0.02],
      ],
      starts: [["n", 0, 0], ["m", 0, 0], ["k", 0, 0]],
      stops: [],
    });
  }

  list.push({
    name: "values moved by sound",
    seconds: 0.3,
    nodes: [
      noise("n", 44),
      { id: "o", type: "osc", frequency: 40, shape: "triangle" },
      { id: "x", type: "gain", gain: 0.4 },
      { id: "y", type: "gain", gain: 9000 },
      { id: "g", type: "gain", gain: 0.6 },
      { id: "f", type: "biquad", filter: "lowpass", frequency: 3000 },
      { id: "p", type: "stereo", pan: 0.8 },
      { id: "m", type: "gain", gain: 0.3 },
    ],
    connect: [
      ["n", "g"], ["o", "x"], ["x", "g.gain"], ["g", "m"],
      // Under 0 Hz and over the highest
      ["o", "y"], ["y", "f.frequency"], ["n", "f"], ["f", "p"],
      ["o", "p.pan"], ["p", "m"],
      ["m", "out"],
    ],
    events: [["g", "gain", "target", 0.2, 0.1, 0.03], ["o", "frequency", "target", 300, 0.05, 0.1]],
    starts: [["n", 0, 0], ["o", 0, 0]],
    stops: [["o", 0.25]],
  });
  list.push({
    name: "a value read once a quantum, moved by a stereo sound",
    seconds: 0.2,
    nodes: [
      noise("l", 45, { frames: 1500 }),
      noise("s", 46, { channels: 2, frames: 500 }),
      { id: "z", type: "gain", gain: 0.3 },
    ],
    connect: [["s", "z"], ["z", "l.playbackRate"], ["l", "out"]],
    events: [["l", "playbackRate", "target", 1.4, 0.05, 0.04]],
    starts: [["l", 0, 0], ["s", 0, 0]],
    stops: [],
    exact: true,
  });

  const carCompressor: Node = { id: "c", type: "compressor", threshold: -8, knee: 12, ratio: 3.5, attack: 0.005, release: 0.12 };
  list.push({
    name: "the car compressor on loud and quiet sound",
    seconds: 0.7,
    nodes: [
      { id: "o", type: "osc", frequency: 140 },
      noise("n", 14),
      { id: "g", type: "gain", gain: 0.05 },
      carCompressor,
      { id: "m", type: "gain", gain: 0.36 },
    ],
    connect: [["o", "g"], ["n", "g"], ["g", "c"], ["c", "m"], ["m", "out"]],
    events: [
      ["g", "gain", "set", 1.6, 0.1],
      ["g", "gain", "set", 0.3, 0.3],
      ["g", "gain", "target", 3, 0.45, 0.02],
      ["g", "gain", "set", 0.02, 0.6],
    ],
    starts: [["o", 0, 0], ["n", 0, 0]],
    stops: [],
  });

  list.push({
    name: "a compressor of its own settings",
    seconds: 0.5,
    nodes: [
      noise("n", 15, { channels: 2 }),
      { id: "g", type: "gain", gain: 2 },
      { id: "c", type: "compressor", threshold: -30, knee: 0, ratio: 20, attack: 0, release: 0.05 },
    ],
    connect: [["n", "g"], ["g", "c"], ["c", "out"]],
    events: [["g", "gain", "set", 0.1, 0.25]],
    starts: [["n", 0, 0]],
    stops: [],
  });

  list.push({
    name: "an engine of loops, filters and a compressor",
    seconds: 0.6,
    nodes: [
      noise("a", 16, { frames: 2040, rate: 44100 }),
      noise("b", 17, { frames: 1720, rate: 44100 }),
      { id: "ga", type: "gain", gain: 0 },
      { id: "gb", type: "gain", gain: 0 },
      { id: "lp", type: "biquad", filter: "lowpass", frequency: 6000, q: 0.5 },
      { id: "sh", type: "biquad", filter: "lowshelf", frequency: 200, gain: 4 },
      { id: "o", type: "osc", frequency: 45 },
      { id: "go", type: "gain", gain: 0.2 },
      carCompressor,
      { id: "m", type: "gain", gain: 0.36 },
    ],
    connect: [
      ["a", "ga"],
      ["b", "gb"],
      ["ga", "lp"],
      ["gb", "lp"],
      ["lp", "sh"],
      ["o", "go"],
      ["go", "sh"],
      ["sh", "c"],
      ["c", "m"],
      ["m", "out"],
    ],
    events: (() => {
      const events: Event[] = [];
      for (let k = 0; k < 34; k++) {
        const t = k / 60;
        const x = k / 33;
        events.push(["a", "playbackRate", "target", 0.8 + x, t, 0.03]);
        events.push(["b", "playbackRate", "target", 0.7 + 0.9 * x, t, 0.03]);
        events.push(["ga", "gain", "target", Math.cos(x * 1.4) * 0.9, t, 0.02]);
        events.push(["gb", "gain", "target", Math.sin(x * 1.4) * 0.9, t, 0.02]);
        events.push(["lp", "frequency", "target", 3000 + 6000 * x, t, 0.05]);
        events.push(["o", "frequency", "target", 45 + 60 * x, t, 0.03]);
      }
      return events;
    })(),
    starts: [["a", 0, 0.01], ["b", 0, 0.02], ["o", 0, 0]],
    stops: [],
  });

  // Values brought to others: evenly and by the same share, from nothing, from a set value and from an approach, in
  // time, between frames and overtaken
  for (const kind of ["linear", "exponential"] as const)
    list.push({
      name: `a gain on ${kind} ramps`,
      seconds: 0.3,
      nodes: [noise("n", 5, { constant: 1 }), { id: "g", type: "gain", gain: 0.2 }],
      connect: [["n", "g"], ["g", "out"]],
      events: [
        ["g", "gain", kind, 0.9, 0.0213],
        ["g", "gain", kind, 0.31, 0.0222],
        ["g", "gain", "set", 0.05, 0.04],
        ["g", "gain", kind, 1.3, 0.0481],
        ["g", "gain", "target", 0.4, 0.06, 0.02],
        ["g", "gain", kind, 0.8, 0.0905],
        ["g", "gain", "target", 0.1, 0.1003, 0.004],
        ["g", "gain", "set", -0.5, 0.13],
        ["g", "gain", kind, 0.5, 0.14],
        ["g", "gain", kind, 0.7, 0.14],
      ],
      starts: [["n", 0, 0]],
      stops: [],
      late: [
        [70, ["g", "gain", kind, 0.2, 0.2]],
        [90, ["g", "gain", kind, 0.6, 0.1]],
        [100, ["g", "gain", kind, 0.3, 0.28]],
        [104, ["g", "gain", "cancel", 0.2]],
      ],
    });
  list.push({
    name: "a tone that falls, as a knock's",
    seconds: 0.3,
    nodes: [{ id: "o", type: "osc", frequency: 440 }, { id: "g", type: "gain", gain: 1 }],
    connect: [["o", "g"], ["g", "out"]],
    events: [
      ["o", "frequency", "set", 95, 0.0101],
      ["o", "frequency", "exponential", 45, 0.1301],
      ["g", "gain", "set", 0, 0.0101],
      ["g", "gain", "linear", 1.6, 0.0181],
      ["g", "gain", "target", 0, 0.0401, 0.05],
    ],
    starts: [["o", 0.0101, 0]],
    stops: [["o", 0.28]],
  });
  list.push({
    name: "two channels into one",
    seconds: 0.1,
    nodes: [noise("n", 81, { channels: 2 }), noise("m", 82), { id: "g", type: "gain", mono: true, gain: 0.7 }],
    connect: [["n", "g"], ["m", "g"], ["g", "out"]],
    events: [],
    starts: [["n", 0, 0]],
    stops: [],
  });

  // Sounds from around the listener: by each side's loudness and as a head hears them
  const places: [number, number, number][] = [
    [0, 0, -9], [9, 0, 0], [-9, 0, 0], [0, 0, 20], [3, 1, -4], [-30, 6, 12], [0, 12, 0], [0.5, -8, 0.5], [0, 0, 0],
    [120, -3, -300], [-4, 2.4, -4.1],
  ];
  for (const head of [false, true])
    places.forEach((at, i) =>
      list.push({
        name: `${head ? "a head's hearing" : "loudness"} of a sound at ${at.join(" ")}`,
        seconds: 0.06,
        nodes: [noise("n", 90 + i, { channels: i % 4 === 3 ? 2 : 1 }), { id: "p", type: "panner", at, full: 7, head: head || undefined }],
        connect: [["n", "p"], ["p", "out"]],
        events: [],
        starts: [["n", 0, 0]],
        stops: [["n", 0.045]],
      }),
    );
  // Cars going past, placed each frame of the game as the web places them
  for (const [name, head, channels] of [["loudness", false, 1], ["loudness, in two channels", false, 2], ["a head's hearing", true, 1]] as const) {
    const late: [number, Event][] = [];
    for (let q = 6; q < 370; q += 6) {
      const now = (q * 128) / SAMPLE_RATE;
      const cut = q === 240;
      const at = cut || q > 240 ? [20 - 30 * now, 0.5, 6] : [Math.sin(9 * now) * 12, 1.5 - 4 * now, -40 + 110 * now];
      ["x", "y", "z"].forEach((axis, i) => {
        if (cut) late.push([q, ["p", axis, "cancel", now]], [q, ["p", axis, "set", at[i], now]]);
        else late.push([q, ["p", axis, "target", at[i], now, 0.015]]);
      });
    }
    list.push({
      name: `${name} of a car going past`,
      seconds: 1.05,
      nodes: [noise("n", 120, { channels }), { id: "p", type: "panner", at: [1, 1, -40], full: 7, head: head || undefined }],
      connect: [["n", "p"], ["p", "out"]],
      events: [],
      starts: [["n", 0, 0]],
      stops: [],
      late,
    });
  }
  list.push({
    name: "a panner changed from one hearing to the other and back, its sound stopping",
    seconds: 0.5,
    nodes: [noise("n", 130), noise("m", 131), { id: "p", type: "panner", at: [5, 0, -5], full: 7 }],
    connect: [["n", "p"], ["m", "p"], ["p", "out"]],
    events: [],
    starts: [["n", 0, 0], ["m", 0.2, 0]],
    stops: [["n", 0.12]],
    late: [
      [12, ["p", "model", "head"]],
      [90, ["p", "model", "loudness"]],
      [101, ["p", "model", "head"]],
      [120, ["p", "x", "target", -8, 0.32, 0.05]],
    ],
  });

  return list;
}

/** Runs in the page: renders one scenario */
async function render(scenario: Scenario, sampleRate: number): Promise<number[]> {
  const frames = Math.round(scenario.seconds * sampleRate);
  const ctx = new OfflineAudioContext(2, frames, sampleRate);
  const made = new Map<string, AudioNode>();
  const xorshift = (seed: number) => {
    let s = seed >>> 0 || 1;
    return () => {
      s ^= s << 13;
      s >>>= 0;
      s ^= s >>> 17;
      s ^= s << 5;
      s >>>= 0;
      return (s / 4294967296) * 2 - 1;
    };
  };
  for (const node of scenario.nodes) {
    if (node.type === "gain") made.set(
        node.id,
        new GainNode(ctx, {
          gain: node.gain ?? 1,
          ...(node.mono ? { channelCount: 1, channelCountMode: "explicit" as const, channelInterpretation: "speakers" as const } : {}),
        }),
      );
    else if (node.type === "panner") {
      const panner = new PannerNode(ctx, {
        panningModel: node.head ? "HRTF" : "equalpower",
        distanceModel: "inverse",
        refDistance: node.full,
        rolloffFactor: 1,
        maxDistance: 10000,
      });
      panner.positionX.value = node.at[0];
      panner.positionY.value = node.at[1];
      panner.positionZ.value = node.at[2];
      made.set(node.id, panner);
    }
    else if (node.type === "biquad")
      made.set(
        node.id,
        new BiquadFilterNode(ctx, {
          type: node.filter,
          frequency: node.frequency ?? 350,
          Q: node.q ?? 1,
          gain: node.gain ?? 0,
        }),
      );
    else if (node.type === "osc") {
      const osc = new OscillatorNode(ctx, { frequency: node.frequency ?? 440, type: node.shape ?? "sine" });
      if (node.sines) osc.setPeriodicWave(new PeriodicWave(ctx, { real: [0, ...node.cosines!], imag: [0, ...node.sines] }));
      made.set(node.id, osc);
    } else if (node.type === "stereo") made.set(node.id, new StereoPannerNode(ctx, { pan: node.pan ?? 0 }));
    else if (node.type === "compressor")
      made.set(
        node.id,
        new DynamicsCompressorNode(ctx, {
          threshold: node.threshold,
          knee: node.knee,
          ratio: node.ratio,
          attack: node.attack,
          release: node.release,
        }),
      );
    else {
      const buffer = new AudioBuffer({ numberOfChannels: node.channels, length: node.frames, sampleRate: node.rate });
      const random = xorshift(node.seed);
      for (let c = 0; c < node.channels; c++) {
        const data = buffer.getChannelData(c);
        for (let i = 0; i < node.frames; i++) data[i] = node.constant ?? random();
      }
      const source = new AudioBufferSourceNode(ctx, { buffer, loop: node.loop ?? true });
      source.playbackRate.value = node.playbackRate ?? 1;
      made.set(node.id, source);
    }
  }
  for (const [from, to] of scenario.connect) {
    const [node, param] = to.split(".");
    if (param) made.get(from)!.connect((made.get(node) as unknown as Record<string, AudioParam>)[param]);
    else made.get(from)!.connect(to === "out" ? ctx.destination : made.get(to)!);
  }
  const give = (event: Event) => {
    if (event[1] === "model") {
      (made.get(event[0]) as PannerNode).panningModel = event[2] === "head" ? "HRTF" : "equalpower";
      return;
    }
    const names: Record<string, string> = { q: "Q", x: "positionX", y: "positionY", z: "positionZ" };
    const param = (made.get(event[0]) as unknown as Record<string, AudioParam>)[names[event[1]] ?? event[1]];
    if (event[2] === "set") param.setValueAtTime(event[3], event[4]);
    else if (event[2] === "target") param.setTargetAtTime(event[3], event[4], event[5]);
    else if (event[2] === "linear") param.linearRampToValueAtTime(event[3], event[4]);
    else if (event[2] === "exponential") param.exponentialRampToValueAtTime(event[3], event[4]);
    else if (event[2] === "value") param.value = event[3];
    else param.cancelScheduledValues(event[3]);
  };
  for (const event of scenario.events) give(event);
  const quanta = [...new Set((scenario.late ?? []).map(([quantum]) => quantum))];
  for (const quantum of quanta)
    ctx.suspend((quantum * 128) / sampleRate).then(() => {
      for (const [when, event] of scenario.late ?? []) if (when === quantum) give(event);
      ctx.resume();
    });
  for (const [id, when, offset] of scenario.starts) {
    const node = made.get(id)!;
    if (node instanceof AudioBufferSourceNode) node.start(when, offset);
    else (node as OscillatorNode).start(when);
  }
  for (const [id, when] of scenario.stops) (made.get(id) as AudioScheduledSourceNode).stop(when);
  const out = await ctx.startRendering();
  const left = out.getChannelData(0);
  const right = out.getChannelData(1);
  const both: number[] = [];
  for (let i = 0; i < frames; i++) both.push(left[i], right[i]);
  return both;
}

/** Sound files decoded by decodeAudioData at SAMPLE_RATE: their length and every 97th sample of each channel */
const DECODED = [
  "test-content/cars/pontiac-bonneville-1958/cars/bonneville-58/audio/engine_ext_on_3000.ogg",
  "public/audio/f1_real_v6_low.wav",
  // Stereo, a tone of its own in each channel (made with ffmpeg's sine source): the Ogg at 48 kHz, the WAV at 32 kHz.
  // The Ogg spans several pages: one whose audio fits in a single page FFmpeg, and so Chromium, reads 128 frames short
  // of the length its last page gives, which libvorbisfile keeps (a 0.6 s file: 28,672 frames against 28,800)
  "native/tests/stereo_tones.ogg",
  "native/tests/stereo_tones.wav",
];

async function decode(base64: string, sampleRate: number) {
  const bytes = Uint8Array.from(atob(base64), (c) => c.charCodeAt(0));
  const ctx = new OfflineAudioContext(1, 1, sampleRate);
  const buffer = await ctx.decodeAudioData(bytes.buffer);
  const picks: number[][] = [];
  for (let c = 0; c < buffer.numberOfChannels; c++)
    picks.push(Array.from(buffer.getChannelData(c).filter((_, i) => i % 97 === 0)));
  return { frames: buffer.length, channels: buffer.numberOfChannels, picks };
}

async function main() {
  const browser = await chromium.launch({ executablePath: process.env.CHROMIUM ?? "/usr/bin/chromium" });
  const page = await browser.newPage();
  const list = scenarios();
  const parts: Float32Array[] = [];
  for (const scenario of list) {
    const samples = await page.evaluate(
      // tsx names functions through a helper of its own, which the page lacks
      `var __name = (f) => f; (${render.toString()})(${JSON.stringify(scenario)}, ${SAMPLE_RATE})`,
    );
    const both = samples as number[];
    scenario.stereo = scenario.nodes.some((node) => (node.type === "noise" && node.channels === 2) || node.type === "stereo" || node.type === "panner");
    if (!scenario.stereo && both.some((v, i) => i % 2 === 0 && v !== both[i + 1]))
      throw new Error(`${scenario.name}: a mono graph whose channels differ`);
    parts.push(Float32Array.from(scenario.stereo ? both : both.filter((_, i) => i % 2 === 0)));
  }
  const decoded = [];
  for (const file of DECODED) {
    const base64 = readFileSync(file).toString("base64");
    const result = await page.evaluate(`var __name = (f) => f; (${decode.toString()})("${base64}", ${SAMPLE_RATE})`);
    decoded.push({ file, ...(result as object) });
  }
  const version = browser.version();
  await browser.close();
  const total = parts.reduce((sum, p) => sum + p.length, 0);
  const all = new Float32Array(total);
  let at = 0;
  for (const part of parts) {
    all.set(part, at);
    at += part.length;
  }
  const folder = process.env.OUT ?? "native/tests";
  writeFileSync(
    `${folder}/audio_scenarios.json`,
    `${JSON.stringify({ chromium: version, sampleRate: SAMPLE_RATE, scenarios: list, decoded }, null, 1)}\n`,
  );
  writeFileSync(`${folder}/audio_reference.f32`, Buffer.from(all.buffer));
  console.error(`${list.length} scenarios, ${total} samples, Chromium ${version}`);
}

main().catch((error) => {
  console.error(error);
  process.exit(1);
});
