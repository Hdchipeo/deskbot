import { createHash } from "node:crypto";
import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import { serveStaticAsset } from "../src/static_assets.mjs";

test("photos use the static binding and never intercept API or WebSocket requests", async () => {
  let calls = 0;
  const env = { ASSETS: { fetch: async request => { calls++; return new Response(new URL(request.url).pathname, { headers: { "Content-Type": "image/webp" } }); } } };
  for (const path of ["/api/auth/me", "/api/device/deskbot-01/status", "/ws/client", "/"]) {
    assert.equal(await serveStaticAsset(new Request("https://dashboard.test" + path), env), null);
  }
  assert.equal(calls, 0);
  const res = await serveStaticAsset(new Request("https://dashboard.test/assets/deskbot/img_7438.webp"), env);
  assert.equal(res.status, 200);
  assert.equal(await res.text(), "/assets/deskbot/img_7438.webp");
  assert.equal(calls, 1);
  assert.equal((await serveStaticAsset(new Request("https://dashboard.test/assets/x", { method: "POST" }), env)).status, 405);
  assert.equal((await serveStaticAsset(new Request("https://dashboard.test/assets/x"), {})).status, 404);
});

test("all twelve Nemo photos are optimized, local and registered for deployment", () => {
  const manifest = JSON.parse(fs.readFileSync(new URL("../photo-manifest.json", import.meta.url)));
  assert.equal(manifest.images.length, 12);
  let total = 0;
  for (const photo of manifest.images) {
    assert.match(photo.output, /^\/assets\/deskbot\/img_\d+\.webp$/);
    const bytes = fs.readFileSync(new URL("../public" + photo.output, import.meta.url));
    assert.equal(bytes.length, photo.size);
    assert.equal(createHash("sha256").update(bytes).digest("hex"), photo.sha256);
    assert.equal(bytes.toString("ascii", 0, 4), "RIFF");
    assert.equal(bytes.toString("ascii", 8, 12), "WEBP");
    assert.ok(photo.width <= 1800 && photo.height <= 1800);
    total += bytes.length;
  }
  assert.ok(total < 4 * 1024 * 1024, "Photo library should remain lightweight");
  const config = JSON.parse(fs.readFileSync(new URL("../wrangler.jsonc", import.meta.url)));
  assert.equal(config.assets.directory, "./public");
  assert.equal(config.assets.binding, "ASSETS");
  assert.equal(config.assets.run_worker_first, true);
});


test("self-hosted font CSS resolves every WOFF2 subset, including Vietnamese, with licenses", () => {
  const root = new URL("../public/assets/fonts/", import.meta.url);
  const css = fs.readFileSync(new URL("fonts.css", root), "utf8");
  const fonts = [...css.matchAll(/url\(\.\/([^)]*)\)/g)].map(m => m[1]);
  assert.equal(fonts.length, 6);
  assert.doesNotMatch(css, /https?:/);
  for (const filename of fonts) {
    assert.equal(fs.readFileSync(new URL(filename, root)).toString("ascii", 0, 4), "wOF2", filename);
  }
  for (const family of ["inter", "jetbrains-mono"]) {
    assert.ok(fonts.includes(`${family}-vietnamese-wght-normal.woff2`));
    assert.match(fs.readFileSync(new URL(`${family}-LICENSE.txt`, root), "utf8"), /SIL OPEN FONT LICENSE/);
  }
});

test("Studio scripts/styles and every SVG icon reference resolve to packaged local assets",()=>{
  const root=new URL('../',import.meta.url);
  const html=fs.readFileSync(new URL('public/index.html',root),'utf8');
  for(const path of ['/assets/studio.js','/assets/studio.css','/assets/lucide-LICENSE.txt'])assert.ok(fs.statSync(new URL('public'+path,root)).size>0,path);
  assert.ok(html.includes('src="/assets/studio.js"'));
  assert.ok(html.includes('href="/assets/studio.css"'));
  const symbols=new Set([...html.matchAll(/<symbol id="([^"]+)"/g)].map(match=>match[1]));
  for(const match of html.matchAll(/<use href="#([^"]+)"/g))assert.ok(symbols.has(match[1]),match[1]);
  const studio=fs.readFileSync(new URL('public/assets/studio.js',root),'utf8');
  for(const match of studio.matchAll(/studioIcon\('([^']+)'\)/g))assert.ok(symbols.has('icon-'+match[1]),match[1]);
  assert.match(fs.readFileSync(new URL('public/assets/lucide-LICENSE.txt',root),'utf8'),/ISC License/);
});
