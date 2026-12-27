/**
 * Which frames the web version's frame-rate cap draws, for `tests/frame_pacer_test.cpp` to compare
 * `core/frame_pacer.hpp` with: fingerprints over made-up runs of frames (screens of many rates with their jitter,
 * missed refreshes, stalls, a clock that jumps, caps changed on the way). From the repository's root:
 *
 *   npx tsx native/tools/frame-pacer-reference.ts > native/tests/frame_pacer_reference.inc
 */
import { FramePacer } from "../../src/lib/render/frame-pacer";
import { around, inputAt, printFingerprints, within } from "./fingerprint";

const COUNT = 2000;
const CAPS = [0, 30, 60, 90, 120];
const RATES = [30, 59.94, 60, 75, 90, 120, 144, 165, 240];
const chance = (share: number) => within(0, 1) < share;
const pick = (list: number[]) => list[Math.floor(within(0, list.length))];

function run(): number[] {
  const pacer = new FramePacer(chance(0.1) ? around(-10, 200) : pick(CAPS));
  const intervalMs = 1000 / pick(RATES);
  const jitterMs = within(0, 2.5);
  const out: number[] = [];
  let nowMs = within(0, 1e6);
  for (let k = 0; k < 300; k++) {
    nowMs += intervalMs;
    if (chance(0.02)) nowMs += intervalMs;
    if (chance(0.005)) nowMs += within(-50, 500);
    if (chance(0.01)) pacer.setCap(chance(0.1) ? around(-10, 200) : pick(CAPS));
    out.push(pacer.shouldDraw(nowMs + within(-jitterMs, jitterMs)) ? 1 : 0, pacer.cap);
  }
  return out;
}

/** Any time at all, one pacer for each cap */
const caps = CAPS.map((cap) => new FramePacer(cap));
printFingerprints("frame-pacer-reference.ts", COUNT, {
  frameRuns: run,
  oddTimes: (i) => {
    const t = inputAt(i);
    return caps.map((p) => (p.shouldDraw(t) ? 1 : 0));
  },
});
