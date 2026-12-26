import http from "node:http";
import fs from "node:fs/promises";
import { fileURLToPath } from "node:url";

const root = new URL("../", import.meta.url);
const port = Number(process.env.PREVIEW_PORT || 19881);
if (!Number.isInteger(port) || port < 1 || port > 65535) throw new Error("Invalid PREVIEW_PORT");

// This server is deliberately loopback-only and never reads production secrets.
const server = http.createServer(async (req, res) => {
  const pathname = new URL(req.url, "http://127.0.0.1").pathname;
  try {
    if (pathname === "/" || pathname === "/index.html") {
      const html = await fs.readFile(new URL("public/index.html", root), "utf8");
      res.writeHead(200, { "Content-Type": "text/html; charset=utf-8", "Cache-Control": "no-store" });
      res.end(html.replace("  <script>", '  <script src="/__preview/fixture.js"></script>\n  <script>'));
    } else if (pathname === "/__preview/fixture.js") {
      res.writeHead(200, { "Content-Type": "text/javascript; charset=utf-8", "Cache-Control": "no-store" });
      res.end(await fs.readFile(new URL("scripts/preview-fixture.js", root)));
    } else if (/^\/assets\/(studio\.(js|css)|lucide-LICENSE\.txt)$/.test(pathname)) {
      const bytes=await fs.readFile(new URL("public"+pathname,root));
      const type=pathname.endsWith(".js") ? "text/javascript; charset=utf-8" : pathname.endsWith(".css") ? "text/css; charset=utf-8" : "text/plain; charset=utf-8";
      res.writeHead(200,{"Content-Type":type,"Cache-Control":"no-store"});res.end(bytes);
    } else if (/^\/assets\/deskbot\/[a-z0-9_-]+\.webp$/.test(pathname)) {
      const bytes = await fs.readFile(new URL("public" + pathname, root));
      res.writeHead(200, { "Content-Type": "image/webp", "Cache-Control": "no-store" });
      res.end(bytes);
    } else if (/^\/assets\/fonts\/[a-zA-Z0-9_-]+\.(woff2|css|txt)$/.test(pathname)) {
      const bytes = await fs.readFile(new URL("public" + pathname, root));
      const type = pathname.endsWith(".woff2") ? "font/woff2" : pathname.endsWith(".css") ? "text/css; charset=utf-8" : "text/plain; charset=utf-8";
      res.writeHead(200, { "Content-Type": type, "Cache-Control": "no-store" });
      res.end(bytes);
    } else if (/^\/api\/device\/[^/]+\/download\//.test(pathname)) {
      // A one-second silent WAV for the recording player in the local preview.
      const bytes = Buffer.alloc(44 + 48000);
      bytes.write("RIFF"); bytes.writeUInt32LE(bytes.length - 8, 4); bytes.write("WAVEfmt ", 8);
      bytes.writeUInt32LE(16, 16); bytes.writeUInt16LE(1, 20); bytes.writeUInt16LE(1, 22);
      bytes.writeUInt32LE(24000, 24); bytes.writeUInt32LE(48000, 28); bytes.writeUInt16LE(2, 32);
      bytes.writeUInt16LE(16, 34); bytes.write("data", 36); bytes.writeUInt32LE(48000, 40);
      res.writeHead(200, { "Content-Type": "audio/wav" }); res.end(bytes);
    } else {
      res.writeHead(404); res.end("Not found");
    }
  } catch (error) {
    if (error.code === "ENOENT") { res.writeHead(404); res.end("Not found"); return; }
    console.error(error.message); res.writeHead(500); res.end("Preview unavailable");
  }
});

server.listen(port, "127.0.0.1", () => {
  console.log(`Deskbot Studio preview: http://127.0.0.1:${port}`);
  console.log(`Sample data only. No connection to production. Source: ${fileURLToPath(root)}`);
});
