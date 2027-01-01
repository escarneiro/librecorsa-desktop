/**
 * What a round does to the player's championship, for made-up results of the seasons in `tests/career_states.json`, as the
 * web's podium says it. For `tests/driven_round_test.cpp`. From the repository's root:
 *
 *   npx tsx native/tools/driven-round-reference.ts > native/tests/driven_round_reference.json
 */
import { readFileSync } from "node:fs";
import { join } from "node:path";
import { parseCareerSave, racePlan, seasonStandings } from "../../src/lib/career/career-state";
import { careerRng, rivalCode } from "../../src/lib/career/rivals";
import { boardChampionship } from "../../src/lib/show/podium-board";
import type { ShowContext } from "../../src/lib/show/show-context";
import type { RaceResultEntry } from "../../src/types/f1";

const states = JSON.parse(readFileSync(join(__dirname, "../tests/career_states.json"), "utf8")).states as Record<string, { save: unknown }>;
const out: object[] = [];
let seed = 1;
for (const [state, { save }] of Object.entries(states)) {
  const parsed = parseCareerSave(save);
  for (const run of parsed.runs) {
    if (!run.season || run.status !== "active") continue;
    const plan = racePlan(run, () => 4000, "ME");
    if (!plan) continue;
    // As `showContextOf` in useCareerDrive.ts, which keeps it to itself
    const code = (who: string) => (who === "me" ? "ME" : rivalCode(run.rivals.find((x) => x.id === who)!, "ME"));
    const standings = seasonStandings(run.season).map((row, i) => ({ position: i + 1, code: code(row.who), points: row.points, isPlayer: row.who === "me" }));
    const ctx = { roundIndex: plan.roundIndex, standings } as unknown as ShowContext;
    const r = careerRng(seed++ * 101);
    const races: object[] = [];
    for (let i = 0; i < 12; i++) {
      const codes = [...plan.drivers.map((d) => d.code), "ME"];
      for (let j = codes.length - 1; j > 0; j--) {
        const k = Math.floor(r() * (j + 1));
        [codes[j], codes[k]] = [codes[k], codes[j]];
      }
      const cars = codes.map((code) => ({ code, running: r() < 0.06, dnf: r() < 0.1, dq: r() < 0.05 }));
      const final = r() < 0.5;
      const results = cars.map((c, j) => ({
        position: j + 1, driverCode: c.code, isPlayer: c.code === "ME", finishTimeS: c.running || c.dnf ? null : 100 + j, dnf: c.dnf, dq: c.dq,
      })) as unknown as RaceResultEntry[];
      races.push({ cars: cars.map((c) => [c.code, c.running, c.dnf, c.dq]), final, board: boardChampionship(ctx, results, final) });
    }
    out.push({ state, id: run.id, races });
  }
}
console.log(JSON.stringify(out));
