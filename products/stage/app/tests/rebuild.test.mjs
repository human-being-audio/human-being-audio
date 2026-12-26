// When the picture is made again: soon after it is lost, and less and less often when that does not help.
import test from "node:test";
import assert from "node:assert/strict";
import { openRebuilder } from "../src/rebuild.ts";

const start = (t) => {
  t.mock.timers.enable({ apis: ["setTimeout", "Date"] });
  let made = 0;
  return { rebuilder: openRebuilder(() => { made += 1; }), made: () => made, after: (ms) => { t.mock.timers.tick(ms); return made; } };
};

test("a lost picture is made again once, however often its loss is told", (t) => {
  const { rebuilder, made, after } = start(t);
  rebuilder.lost();
  rebuilder.lost();
  assert.equal(made(), 0);
  assert.equal(after(1000), 1);
  assert.equal(after(60000), 1);
});
test("a picture lost again and again is made again less and less often, but never given up", (t) => {
  const { rebuilder, made, after } = start(t);
  for (let n = 0; n < 60; n += 1) { rebuilder.lost(); after(1000); }
  assert.ok(made() >= 4 && made() <= 7, `${made()} in the first minute`);
  after(30000);
  const before = made();
  rebuilder.lost();
  assert.equal(after(30000), before + 1);
});
test("after a quiet spell the next loss is mended soon again", (t) => {
  const { rebuilder, made, after } = start(t);
  for (let n = 0; n < 30; n += 1) { rebuilder.lost(); after(1000); }
  after(120000);
  const before = made();
  rebuilder.lost();
  assert.equal(after(1000), before + 1);
});
test("waking makes it again at once, instead of a rebuild still waiting", (t) => {
  const { rebuilder, made, after } = start(t);
  rebuilder.lost();
  rebuilder.now();
  assert.equal(made(), 1);
  assert.equal(after(60000), 1);
});
