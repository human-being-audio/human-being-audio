// What scenes hear: real sound when a track sends it, shapes made from the drum notes when none does,
// and never one passed off as the other.
import test from "node:test";
import assert from "node:assert/strict";
import { deliver, trackFrame, applyKnobs } from "../engine/link.js";

const heard = (over = {}) => ({ low: 0.4, mid: 0.3, high: 0.2, onset: 0.1, bright: 0.6, noise: 0.25, pitch: 45.5, bands: Array(8).fill(0.5), spectrum: Array(64).fill(0.25), ...over });
const line = (id, role, us, over = {}) => ({ id, role, us, ppq: us / 5e5, bpm: 120, playing: true, sig: [4, 4], level: 0.1, knobs: Array(8).fill(0.5), notes: [], held: [], ...over });
const hear = (lines) => { const links = new Map(); for (const one of lines) deliver(links, one, one.us); return links; };
const frame = (links, now, options = {}) => trackFrame(links, now, { n: 0, dt: 1 / 60, width: 960, height: 540, startBeat: 0, ...options }).frame;

test("with sound, the levels are the sound's own and the frame says so", () => {
  const f = frame(hear([line("mix", 5, 1e6, { hear: heard() })]), 1.01e6);
  assert.equal(f.hears, true);
  assert.deepEqual([f.low, f.mid, f.high, f.bright, f.noise, f.pitch], [0.4, 0.3, 0.2, 0.6, 0.25, 45.5]);
  assert.ok(f.bands instanceof Float32Array && f.bands.length === 8);
  assert.ok(f.spectrum instanceof Float32Array && f.spectrum.length === 64 && f.spectrum[63] === 0.25);
});
test("without sound, the drum notes shape the levels and the frame does not claim to hear", () => {
  const f = frame(hear([line("drums", 0, 1e6, { notes: [[1, 36, 1, 1, 2, 1e6]] })]), 1e6);
  assert.equal(f.hears, false);
  assert.equal(f.pitch, null);
  assert.equal(f.kick, 1);
  assert.equal(f.low, 1);
});
test("Stage Sound is heard first, then the drums track, then any track with sound", () => {
  const all = [line("layer", 1, 1e6, { hear: heard({ low: 0.1 }) }), line("drums", 0, 1e6, { hear: heard({ low: 0.2 }) }), line("mix", 5, 1e6, { hear: heard({ low: 0.3 }) })];
  assert.equal(frame(hear(all), 1e6).low, 0.3);
  assert.equal(frame(hear(all.slice(0, 2)), 1e6).low, 0.2);
  assert.equal(frame(hear(all.slice(0, 1)), 1e6).low, 0.1);
});
test("a stopped DAW's sound does not win over a playing one", () => {
  const links = hear([line("idle", 5, 1e6, { playing: false, hear: heard({ low: 0.9 }) }), line("live", 1, 1e6, { hear: heard({ low: 0.1 }) })]);
  assert.equal(frame(links, 1e6).low, 0.1);
});
test("the last analysis holds between frames and is dropped after half a second", () => {
  const lines = [line("mix", 5, 1e6, { hear: heard() }), line("mix", 5, 1.4e6), line("mix", 5, 1.6e6)];
  assert.equal(frame(hear(lines.slice(0, 2)), 1.45e6).hears, true);
  assert.equal(frame(hear(lines), 1.6e6).hears, false);
});
test("onset comes from the drum notes, or from the sound when there is no drums track", () => {
  const mix = line("mix", 5, 1e6, { hear: heard({ onset: 0.8 }) });
  assert.equal(frame(hear([mix]), 1e6).onset, 0.8);
  assert.equal(frame(hear([mix, line("drums", 0, 1e6)]), 1e6).onset, 0);
  assert.equal(frame(hear([mix]), 1e6).kick, 0);
});
test("each layer hears its own track, and nothing when that track has no sound", () => {
  const { layers } = trackFrame(hear([line("a", 1, 1e6, { level: 0.2, hear: heard({ pitch: null }) }), line("b", 2, 1e6)]), 1e6, { n: 0, dt: 1 / 60, width: 960, height: 540, startBeat: 0, layers: 2 });
  assert.equal(layers[0].own.low, 0.4);
  assert.equal(layers[0].own.pitch, null);
  assert.ok(Math.abs(layers[0].own.level - 0.8) < 1e-9);
  assert.equal(layers[1].own, null);
});
test("a sound that is broken or out of range never reaches a scene", () => {
  const f = frame(hear([line("mix", 5, 1e6, { hear: { low: 7, mid: null, high: "x", onset: -1, bright: 2, noise: NaN, pitch: "loud", bands: [3], spectrum: null } })]), 1e6);
  assert.deepEqual([f.low, f.mid, f.high, f.bright, f.noise, f.pitch], [1, 0, 0, 1, 0, null]);
  assert.deepEqual([f.bands.length, f.bands[0], f.spectrum.length], [8, 1, 64]);
});
test("a take from before knobs were modulated still moves them", () => {
  const { layers } = trackFrame(hear([{ ...line("a", 1, 1e6), knobs: undefined, macros: [0.9, 0, 0, 0, 0, 0, 0, 0] }]), 1e6, { n: 0, dt: 1 / 60, width: 960, height: 540, startBeat: 0, layers: 1 });
  assert.equal(layers[0].knobs[0], 0.9);
});
test("a knob at the middle is the scene's default, and a switch is only ever 0 or 1", () => {
  const scene = { params: {}, manifest: { params: [{ name: "hue", type: "number", default: 200, min: 0, max: 360 }, { name: "mirror", type: "boolean", default: 1 }] } };
  applyKnobs(scene, [0.5, 0.5]); assert.deepEqual(scene.params, { hue: 200, mirror: 1 });
  applyKnobs(scene, [0, 0.3]); assert.deepEqual(scene.params, { hue: 0, mirror: 0 });
  applyKnobs(scene, [1, 0.7]); assert.deepEqual(scene.params, { hue: 360, mirror: 1 });
});
test("the same lines at the same moment give the same frame", () => {
  const lines = [line("mix", 5, 1e6, { hear: heard() }), line("drums", 0, 1e6, { notes: [[1, 38, 1, 0.7, 2, 1e6]] })];
  assert.deepEqual(frame(hear(lines), 1.1e6), frame(hear(lines), 1.1e6));
});
