import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";

const source = fs
  .readFileSync(new URL("../src/worker.mjs", import.meta.url), "utf8")
  .replace('import { DurableObject } from "cloudflare:workers";', "class DurableObject {}")
  .replaceAll(/from "(\.\/[^"]+)"/g, (_, p) => `from "${new URL("../src/" + p, import.meta.url).href}"`);

const { splitTranslateClauses, DeskbotSessionDO } = await import(
  "data:text/javascript;base64," + Buffer.from(source).toString("base64")
);

test("keeps short phrase in a single translation clause", () => {
  assert.deepEqual(splitTranslateClauses("Hello there, how are you today?"), [
    "Hello there, how are you today?",
  ]);
});

test("splits multi-clause English sentence along natural punctuation", () => {
  const input =
    "Good morning! I checked your schedule for today, and you have a design review at 10 AM followed by lunch.";
  const clauses = splitTranslateClauses(input);
  assert.ok(clauses.length >= 2, `expected >= 2 clauses, got ${clauses.length}`);
  assert.ok(clauses.every((c) => c.length >= 10), "clauses must not be tiny fragments");
  assert.equal(clauses.join(" "), input);
});

test("splits CJK/Japanese sentences on full-width punctuation", () => {
  const input =
    "おはようございます。今日はとてもいい天気ですね、午後は一緒に音楽を聴きましょうか？楽しみですね！";
  const clauses = splitTranslateClauses(input);
  assert.ok(clauses.length >= 2, `expected >= 2 CJK clauses, got ${clauses.length}`);
});

test("splits long run-on clause near midpoint and honors maxClauses cap", () => {
  const runOn =
    "This is a very long continuous explanation without punctuation that keeps going forward with many helpful details for the listener to read comfortably on a tiny round screen while sitting at the desk";
  const splitOnce = splitTranslateClauses(runOn);
  assert.equal(splitOnce.length, 2);

  const many = Array.from({ length: 10 }, (_, idx) => `Clause number ${idx + 1} is fairly detailed.`).join(" ");
  const capped = splitTranslateClauses(many, 4);
  assert.equal(capped.length, 4);
});

test("streams translated clauses in order even when second clause resolves faster", async () => {
  const d = Object.create(DeskbotSessionDO.prototype);
  d._translateCache = new Map();
  d._latestTranslateReqId = 0;
  d.env = {
    AI: {
      async run(_model, { text }) {
        if (text.startsWith("Good morning")) {
          await new Promise((r) => setTimeout(r, 35));
          return { translated_text: "Chào buổi sáng!" };
        }
        await new Promise((r) => setTimeout(r, 5));
        return { translated_text: "Hôm nay bạn có cuộc họp lúc 10 giờ." };
      },
    },
  };
  const messages = [];
  const ws = { readyState: 1, send: (m) => messages.push(JSON.parse(m)) };
  const input =
    "Good morning friend! Today you have a design review meeting scheduled at 10 AM sharp.";
  await d._handleTranslateRequest(ws, { req_id: 7, text: input, target: "vi" });

  assert.equal(messages.length, 2);
  assert.deepEqual(messages[0], {
    type: "translate_res",
    req_id: 7,
    ok: true,
    text: "Chào buổi sáng!",
    partial: true,
    chunk: 1,
    total: 2,
    source_lang: "en",
  });
  assert.deepEqual(messages[1], {
    type: "translate_res",
    req_id: 7,
    ok: true,
    text: "Chào buổi sáng! Hôm nay bạn có cuộc họp lúc 10 giờ.",
    partial: false,
    chunk: 2,
    total: 2,
    source_lang: "en",
  });
});
