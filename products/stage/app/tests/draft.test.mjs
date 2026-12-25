// The draft on screen, and the job that fills it. The person can move on while a job runs.
import test from "node:test";
import assert from "node:assert/strict";
import { runDraft } from "../src/draft.ts";

// The app's page and its bridge: each `agent:make` stays open until the test ends it.
function page() {
  const shown = { draft: null }, jobs = [], hearing = new Set();
  const stage = {
    call: (_name, payload) => new Promise((resolve) => jobs.push({ payload, end: resolve })),
    onAgentEvent: (run) => { hearing.add(run); return () => hearing.delete(run); },
  };
  const setDraft = (change) => { shown.draft = change(shown.draft); };
  return { shown, jobs, hearing, setDraft, say: (what) => hearing.forEach((run) => run({ seconds: 1, what })), run: (request) => runDraft(stage, setDraft, request, {}, null) };
}

test("a job fills its own draft", async () => {
  const { shown, jobs, hearing, say, run } = page();
  const running = run("rings");
  say("Thinking");
  assert.deepEqual([shown.draft.request, shown.draft.events.length, shown.draft.made], ["rings", 1, null]);
  jobs[0].end({ error: "Stopped." });
  await running;
  assert.deepEqual([shown.draft.made, hearing.size], [{ error: "Stopped." }, 0]);
});
test("a job that ends after the person has moved on leaves the next draft alone", async () => {
  const { shown, jobs, setDraft, run } = page();
  const first = run("rings");
  setDraft(() => null);
  const second = run("a tunnel");
  jobs[0].end({ error: "Stopped." });
  await first;
  assert.deepEqual([shown.draft.request, shown.draft.made], ["a tunnel", null]);
  jobs[1].end({ url: "/home/library/scenes/tunnel.html" });
  await second;
  assert.equal(shown.draft.made.url, "/home/library/scenes/tunnel.html");
});
