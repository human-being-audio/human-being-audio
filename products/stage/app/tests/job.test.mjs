// The agent's jobs, one at a time, and what a stop reaches.
import test from "node:test";
import assert from "node:assert/strict";
import { openJobs } from "../main/job.mjs";

// Work that ends only when it is let go, as a check does, and answers whether it had been stopped.
function work() {
  const held = { began: false };
  const over = new Promise((resolve) => { held.end = resolve; });
  held.run = async (signal) => { held.began = true; await over; return signal.aborted ? "stopped" : "made"; };
  return held;
}
const turn = () => new Promise((resolve) => setImmediate(resolve));

test("a second job is refused while one runs, and taken once it is over", async () => {
  const jobs = openJobs(), first = work(), second = work();
  const running = jobs.start(first.run);
  assert.equal(jobs.start(second.run), null);
  first.end();
  assert.equal(await running, "made");
  second.end();
  assert.equal(await jobs.start(second.run), "made");
});
test("a stop asked for as the job starts still reaches it", async () => {
  const jobs = openJobs(), first = work();
  const running = jobs.start(first.run);
  jobs.stop();
  first.end();
  assert.equal(await running, "stopped");
});
test("the job after a stopped one waits for it to end, whatever its end, and can be stopped as it waits", async () => {
  const jobs = openJobs(), first = work(), second = work(), third = work();
  const running = jobs.start((signal) => first.run(signal).then(() => { throw new Error("no disk"); }));
  await turn();
  jobs.stop();
  const next = jobs.start(second.run);
  await turn();
  assert.deepEqual([first.began, second.began], [true, false]);
  assert.equal(jobs.start(third.run), null);
  jobs.stop();
  first.end();
  second.end();
  await assert.rejects(running, /no disk/);
  assert.equal(await next, "stopped");
  third.end();
  assert.equal(await jobs.start(third.run), "made");
});
