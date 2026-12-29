// The converter the program carries, for the Mods panel's "From another game": upstream's bundle of the import tools
// (launcher/converter/build.mjs: each script with its npm packages in one file, so that no npm is needed), with what
// prepares a computer to run it. `desktop.json` beside it tells one version from another.
//
// Usage: node native/converter/bundle.mjs <folder>       (needs the repository's npm packages: npm ci --ignore-scripts)
import { execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { cpSync, readdirSync, readFileSync, writeFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const repo = join(here, "..", "..");
if (!process.argv[2]) {
  console.error("usage: node native/converter/bundle.mjs <folder>");
  process.exit(1);
}
const out = resolve(process.argv[2]);

execFileSync(process.execPath, [join(repo, "launcher", "converter", "build.mjs"), "--out", out], { stdio: "inherit" });
cpSync(join(here, "prepare.py"), join(out, "prepare.py"));
cpSync(join(here, "requirements.txt"), join(out, "requirements.txt"));
cpSync(join(repo, "LICENSE"), join(out, "LICENSE"));

const hash = (files) => {
  const sum = createHash("sha256");
  for (const f of files) sum.update(f).update("\0").update(readFileSync(join(out, f))).update("\0");
  return sum.digest("hex").slice(0, 32);
};
const { python } = JSON.parse(readFileSync(join(out, "converter.json"), "utf8"));
const requirements = [...python.requirements, "requirements.txt"];
const files = readdirSync(out, { recursive: true, withFileTypes: true })
  .filter((e) => e.isFile())
  .map((e) => join(e.parentPath, e.name).slice(out.length + 1).replaceAll("\\", "/"))
  .sort();
writeFileSync(
  join(out, "desktop.json"),
  `${JSON.stringify({ id: hash(files), packages: hash([...requirements, "prepare.py"]), python: python.version, requirements }, null, 2)}\n`,
);
