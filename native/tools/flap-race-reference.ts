/**
 * When a race lets a car open its flaps, by upstream's own code: the car ahead on the road, the one-second rule and the
 * lockout after rain (`overtaking-rules.ts`, for cars up to 2025).
 *
 *   npx tsx native/tools/flap-race-reference.ts > native/tests/flap_race_reference.json
 */
import { carAheadOnRoad, earnedAtDetection, WetDrsLockout } from "../../src/lib/sim/overtaking-rules";
import { mulberry32 } from "../../src/lib/audio/ui-sound";

const dice = mulberry32(5);
const pick = <T>(from: readonly T[]): T => from[Math.floor(dice() * from.length)];

const ahead = Array.from({ length: 300 }, () => {
  const lap = pick([1200, 4657.3, 20832]);
  const me = (dice() * 6 - 0.2) * lap;
  const others = Array.from({ length: Math.floor(dice() * 7) }, (_, car) => ({
    car,
    // Beside it, or just so many laps away, too
    distM: pick([(dice() * 6 - 0.2) * lap, me + (Math.floor(dice() * 5) - 2) * lap, me + dice() * 40 - 20]),
  }));
  const found = carAheadOnRoad(me, others, lap);
  return { lap, me, others: others.map((o) => o.distM), found: found && [found.car.car, found.roadGapM, found.passedHereAtDistM] };
});

const earned = [null, 0, 0.4, 0.999, 1, 1.0000001, 3].flatMap((gapAheadS) =>
  [0, 1, 2, 3, 40].map((leaderLapsCompleted) => ({ gap: gapAheadS, laps: leaderLapsCompleted, earns: earnedAtDetection({ rules: "drs-rear", gapAheadS, leaderLapsCompleted }) })),
);

const lockout = Array.from({ length: 30 }, () => {
  const wet = new WetDrsLockout();
  let laps = 0;
  let dry = dice() < 0.5;
  return Array.from({ length: 60 }, () => {
    if (dice() < 0.3) laps++;
    if (dice() < 0.15) dry = !dry;
    const event = wet.update(dry, laps);
    return [dry, laps, event?.kind ?? null, wet.locked];
  });
});

console.log(JSON.stringify({ ahead, earned, lockout }));
