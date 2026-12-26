/**
 * Which of a field's cars the web draws (`selectVisibleCars`), frame after frame, for tests/visible_cars_test.cpp.
 *
 * In a checkout of upstream's main with this folder and `native/tests` copied into it, from the repository's root:
 *   npx tsx native/tools/visible-cars-reference.ts > native/tests/visible_cars_reference.json
 */
import { autoMaxVisibleCars, selectVisibleCars, type VisibleCarSlot } from "../../src/lib/render/visible-cars";

let seed = 86;
const random = () => {
  // mulberry32
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const within = (lo: number, hi: number) => lo + (hi - lo) * random();

const fields = [];
for (const [count, most] of [[24, 8], [24, 12], [20, 4], [11, 20], [23, 0], [30, 20], [13, 12], [1, 4]]) {
  const cars: VisibleCarSlot[] = Array.from({ length: count }, () => ({ camDistM: within(20, 300), playerDistM: Infinity, followed: false, drawn: true, changedAtS: -Infinity }));
  // Each closes in or falls back at its own rate
  const rates = cars.map(() => within(-30, 30));
  const frames = [];
  let now = within(0, 1000);
  for (let f = 0; f < 60; f++) {
    now += within(0.01, 0.35);
    cars.forEach((car, i) => {
      if (random() < 0.04) rates[i] = within(-30, 30);
      // Some stand just as far as another
      car.camDistM = random() < 0.05 ? cars[(i + 1) % count].camDistM : Math.max(1, car.camDistM + rates[i] * 0.2);
      // Half of the time nobody drives
      car.playerDistM = f % 20 < 10 ? Infinity : Math.max(0, car.camDistM + within(-12, 12));
      if (random() < 0.01) car.followed = !car.followed;
    });
    const seen = cars.map((c) => [c.camDistM, c.playerDistM === Infinity ? null : c.playerDistM, c.followed ? 1 : 0]);
    const drawn = selectVisibleCars(cars, most, now);
    frames.push({ now, seen, drawn, which: cars.map((c) => (c.drawn ? "1" : "0")).join("") });
  }
  fields.push({ most, frames });
}
// The edges of the rules, each car by itself against a limit that leaves it out
const edges = [[35, 1], [35.0001, 1], [1, 25], [1, 25.0001]].map(([player, camera], i) => {
  const cars: VisibleCarSlot[] = [
    { camDistM: i < 2 ? 200 : camera, playerDistM: i < 2 ? player : 200, followed: false, drawn: false, changedAtS: -Infinity },
    { camDistM: 26, playerDistM: 200, followed: false, drawn: true, changedAtS: -Infinity },
    { camDistM: 27, playerDistM: 200, followed: false, drawn: true, changedAtS: -Infinity },
  ];
  // Leaves no place for the first by its distance
  cars[0].camDistM = i < 2 ? 200 : camera;
  const seen = cars.map((c) => [c.camDistM, c.playerDistM]);
  const drawn = selectVisibleCars(cars, i < 2 ? 2 : 1, 5);
  return { most: i < 2 ? 2 : 1, seen, drawn, which: cars.map((c) => (c.drawn ? "1" : "0")).join("") };
});
console.log(JSON.stringify({ fields, edges, usual: { high: autoMaxVisibleCars("high", false), medium: autoMaxVisibleCars("medium", false), low: autoMaxVisibleCars("low", false) } }));
