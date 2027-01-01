/**
 * What the web's career tells the show before a round, for the seasons in `tests/career_states.json`: who takes part, in
 * the order of its list, and the championship before it; and how it takes a player's name apart. For
 * `tests/show_context_test.cpp`. From the repository's root:
 *
 *   npx tsx native/tools/show-context-reference.ts > native/tests/show_context_reference.json
 */
import { readFileSync } from "node:fs";
import { join } from "node:path";
import { transformSync } from "esbuild";
import { parseCareerSave, racePlan, seasonStandings } from "../../src/lib/career/career-state";
import { rivalCode } from "../../src/lib/career/rivals";
import { hasStandings, type ShowContext, type ShowDriver } from "../../src/lib/show/show-context";

// The web keeps these to itself: their own text, run here
const source = (file: string) => readFileSync(join(__dirname, "../../src/components", file), "utf8");
function between(text: string, from: string, to: string): string {
  const start = text.indexOf(from);
  const end = text.indexOf(to, start + from.length);
  if (start < 0 || end < 0) throw new Error(`not found: ${from}`);
  return text.slice(start, end);
}
const drive = source("career/useCareerDrive.ts");
const code = [
  between(drive, "function showPlayer(", "\n}\n") + "\n}",
  between(drive, "function showContextOf(", "\n}\n") + "\n}",
  `function fieldOf(ctx) {${between(source("hud/pre-race/PreRaceShow.tsx"), "if (!ctx) return [];\n    const all", "  }, [ctx]);")}}`,
].join("\n");
const { showPlayer, showContextOf, fieldOf } = new Function(
  "rivalCode", "seasonStandings", "hasStandings",
  `${transformSync(code, { loader: "ts" }).code}; return { showPlayer, showContextOf, fieldOf };`,
)(rivalCode, seasonStandings, hasStandings) as {
  showPlayer: (profile: object) => ShowDriver;
  showContextOf: (run: object, plan: object, profile: object, conditions: object) => ShowContext;
  fieldOf: (ctx: ShowContext) => ShowDriver[];
};

const names = ["", "  ", "Ana", "Ana Souza", " Ana  Maria Souza ", "Driver 7", "Ana 7 B", "Ana 12a", "Zoë Ångström", "Иван Петров", "A -", "- A", "42"];
const states = JSON.parse(readFileSync(join(__dirname, "../tests/career_states.json"), "utf8")).states as Record<string, { save: unknown }>;
const rounds: object[] = [];
for (const [state, { save }] of Object.entries(states))
  for (const run of parseCareerSave(save).runs) {
    if (!run.season || run.status !== "active") continue;
    // One of its rivals has the player's letters too
    for (const me of ["ME", run.rivals[0].code]) {
      const plan = racePlan(run, () => 4000, me);
      if (!plan) continue;
      const ctx = showContextOf(run, plan, { name: "Ana Souza", code: me, color: "#123456" }, { weather: "clear", timeOfDay: "midday" });
      rounds.push({
        state, id: run.id, me, ...ctx, drivers: [...plan.drivers.map((d) => ctx.drivers[d.code]), ctx.drivers[me]],
        shown: hasStandings(ctx), field: fieldOf(ctx).map((d) => d.code),
      });
    }
  }
console.log(JSON.stringify({ players: names.map((name) => ({ name, is: showPlayer({ name, code: "ME", color: "#123456" }) })), rounds }));
