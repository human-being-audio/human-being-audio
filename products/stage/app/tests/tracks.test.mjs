// What the app's page says of the tracks it hears.
import test from "node:test";
import assert from "node:assert/strict";
import { knobsByRole, playingFirst } from "../src/tracks.ts";

const track = (role, playing, ...knobs) => ({ role, playing, knobs });

test("two tracks on one layer show the playing one's knobs, whichever connected first", () => {
  const [stopped, playing] = [track(1, false, 0.1), track(1, true, 0.9)];
  for (const tracks of [[stopped, playing], [playing, stopped]]) assert.deepEqual(knobsByRole(playingFirst(tracks)), { 1: [0.9] });
});
test("of two playing, or two stopped, the first to connect is shown, as on the output", () => {
  for (const playing of [true, false]) assert.deepEqual(knobsByRole(playingFirst([track(2, playing, 0.2), track(2, playing, 0.7)])), { 2: [0.2] });
});
test("each layer has its own knobs, to a hundredth", () => {
  assert.deepEqual(knobsByRole(playingFirst([track(1, true, 0.123456), track(2, true, 0.5)])), { 1: [0.12], 2: [0.5] });
});
