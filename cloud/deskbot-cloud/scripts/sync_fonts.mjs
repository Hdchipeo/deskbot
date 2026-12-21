import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");
const target = path.join(root, "public/assets/fonts");
fs.mkdirSync(target, { recursive: true });
let css = "/* Self-hosted variable fonts; source packages and OFL licenses are pinned. */\n";
for (const [pkg, family] of [["inter", "Inter"], ["jetbrains-mono", "JetBrains Mono"]]) {
  const source = path.join(root, "node_modules/@fontsource-variable", pkg);
  const original = fs.readFileSync(path.join(source, "index.css"), "utf8");
  for (const match of original.matchAll(/\/\* ([^*]+) \*\/\s*(@font-face\s*\{[^}]+\})/g)) {
    if (!new RegExp(`^${pkg}-(latin|latin-ext|vietnamese)-wght-normal$`).test(match[1])) continue;
    const filename = match[2].match(/\.\/files\/([^')]+)/)[1];
    fs.copyFileSync(path.join(source, "files", filename), path.join(target, filename));
    css += match[2].replace(/font-family: '[^']+'/g, `font-family: '${family}'`).replaceAll("./files/", "./") + "\n";
  }
  fs.copyFileSync(path.join(source, "LICENSE"), path.join(target, `${pkg}-LICENSE.txt`));
}
fs.writeFileSync(path.join(target, "fonts.css"), css);
console.log("Synced Inter + JetBrains Mono (Latin, Latin Ext, Vietnamese)");
