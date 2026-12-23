// The agent's loop, against a stand-in for the API: what it sends, what it runs, and what it says when
// a reply ends badly.
import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs/promises";
import os from "node:os";
import path from "node:path";
import Anthropic from "@anthropic-ai/sdk";
import { explain, writeFile } from "../main/agent.mjs";
import { fakeAnthropic } from "./anthropic.mjs";

const use = (id, name, input) => ({ type: "tool_use", id, name, input });
const thought = { type: "thinking", thinking: "", signature: "sig" };
const calls = (...content) => ({ content: [thought, ...content], stop_reason: "tool_use" });
const done = (text = "Rings.") => ({ content: [{ type: "text", text }], stop_reason: "end_turn" });

async function run(turns, { check, existing, signal, model = "claude-opus-5-6" } = {}) {
  const api = await fakeAnthropic({ turns });
  const file = path.join(await fs.mkdtemp(path.join(os.tmpdir(), "stage-agent-")), "scene.html");
  const checked = [], events = [];
  try {
    const result = await writeFile({
      client: new Anthropic({ apiKey: "sk-ant-test", baseURL: api.url, maxRetries: 0 }), model, instructions: "the contract", field: "html", request: "rings", file, url: "/x.html", existing, signal,
      onEvent: (event) => events.push(event.what),
      check: async (url, text) => { checked.push(text); return check ? check(text) : { report: { passed: true }, pictures: ["AAAA"] }; },
    });
    return { result, checked, events, requests: api.requests, text: await fs.readFile(file, "utf8").catch(() => null) };
  } finally {
    await api.close();
  }
}

test("a request names the model, the effort and the fallback, and offers the two tools", async () => {
  const { requests, result } = await run([calls(use("a", "write", { html: "<p>1" })), done()], { model: "claude-sonnet-5-6" });
  const { body, headers } = requests[0];
  assert.equal(body.model, "claude-sonnet-5-6");
  assert.deepEqual([body.stream, body.max_tokens, body.output_config.effort, body.fallbacks], [true, 128000, "medium", "default"]);
  assert.match(headers["anthropic-beta"], /server-side-fallback-2026-07-01/);
  assert.deepEqual(body.tools.map((tool) => [tool.name, tool.eager_input_streaming]), [["write", true], ["edit", true]]);
  for (const gone of ["temperature", "top_p", "tool_choice", "thinking"]) assert.equal(gone in body, false, gone);
  assert.deepEqual([result.passed, result.said, result.note, result.usage.output], [true, "Rings.", null, 40]);
});
test("the conversation only grows, and replies go back exactly as they came", async () => {
  const { requests } = await run([calls(use("a", "write", { html: "<p>1" })), calls(use("b", "edit", { find: "1", replace: "2" })), done()]);
  const [first, second, third] = requests.map((request) => request.body.messages);
  assert.deepEqual(second.slice(0, first.length), first);
  assert.deepEqual(third.slice(0, second.length), second);
  assert.deepEqual(second[1].content[0], thought);
  assert.equal(second[2].content[0].content[1].source.media_type, "image/jpeg");
});
test("two edits in one reply cost one check, of the final file", async () => {
  const { checked, requests, text } = await run([calls(use("a", "edit", { find: "one", replace: "1" }), use("b", "edit", { find: "two", replace: "$&2" })), done()], { existing: "one two" });
  assert.deepEqual(checked, ["1 $&2"]);
  assert.equal(text, "1 $&2");
  const results = requests[1].body.messages.at(-1).content;
  assert.deepEqual(results.map((result) => result.tool_use_id), ["a", "b"]);
  assert.equal(typeof results[0].content, "string");
});
test("an edit that does not match once, or an input that is not whole, is an error and runs nothing", async () => {
  const { checked, requests } = await run([calls(use("a", "edit", { find: "x", replace: "y" }), use("b", "write", { htm: "<p>" })), done("Nothing.")], { existing: "x x" });
  assert.deepEqual(checked, []);
  const [twice, broken] = requests[1].body.messages.at(-1).content;
  assert.ok(twice.is_error && /matched 2 times/.test(twice.content));
  assert.ok(broken.is_error && /INVALID_JSON/.test(broken.content));
});
test("a file cut off at the token limit is never saved or played", async () => {
  const { result, checked, text } = await run([{ content: [use("a", "write", { html: "<p>half" })], stop_reason: "max_tokens" }]);
  assert.deepEqual([checked, text, result.passed], [[], null, false]);
  assert.match(result.note, /too long/);
});
test("a refusal says so, and keeps what had already passed", async () => {
  const { result, text } = await run([calls(use("a", "write", { html: "<p>ok" })), { content: [], stop_reason: "refusal" }]);
  assert.deepEqual([result.passed, text], [true, "<p>ok"]);
  assert.match(result.note, /declined/);
});
test("a model that never passes stops, and the result says how it ended", async () => {
  const turns = Array.from({ length: 12 }, (_, i) => calls(use(`t${i}`, "write", { html: `<p>${i}` })));
  const { result, requests } = await run(turns, { check: async () => ({ report: { passed: false }, pictures: [] }) });
  assert.equal(requests.length, 10);
  assert.equal(result.passed, false);
  assert.match(result.note, /10 tries/);
});
test("a job the person stops ends at once", async () => {
  const stop = new AbortController();
  await assert.rejects(run([calls(use("a", "write", { html: "<p>" })), done()], { signal: stop.signal, check: async () => { stop.abort(); return { report: { passed: true }, pictures: [] }; } }), (error) => explain(error, stop.signal.aborted) === "Stopped.");
});
test("a bad key is explained without repeating it", async () => {
  const api = await fakeAnthropic();
  const client = new Anthropic({ apiKey: "sk-ant-secret", baseURL: api.url, maxRetries: 0 });
  const error = await client.beta.messages.create({ model: "claude-opus-5-6", max_tokens: 1, messages: [{ role: "user", content: "x" }] }).catch((e) => e);
  await api.close();
  assert.match(explain(error), /did not accept/);
  assert.doesNotMatch(explain(error), /secret/);
});
