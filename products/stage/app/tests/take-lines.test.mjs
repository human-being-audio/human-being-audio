// A take's lines come out whole and in order however the file arrives, and can be read again from the top.
import test from "node:test";
import assert from "node:assert/strict";
import { openTake } from "../engine/take-lines.js";

const text = (lines) => `${[{ take: 1, sound: null }, ...lines].map((line) => JSON.stringify(line)).join("\n")}\n`;
// `size` bytes at a time, so a line, and a letter of more than one byte, is cut anywhere.
const served = (t, body, size = 7) => t.mock.method(globalThis, "fetch", async () => {
  const bytes = new TextEncoder().encode(body);
  let at = 0;
  return new Response(new ReadableStream({ pull(control) { if (at >= bytes.length) return control.close(); control.enqueue(bytes.slice(at, (at += size))); } }));
});
const rest = async (take) => {
  const all = [];
  for (let line; (line = await take.peek()); take.skip()) all.push(line);
  return all;
};
const LINES = [{ us: 1, id: "é" }, { us: 2 }, { us: 3, id: "ü𝄞" }];

test("lines cut anywhere come out whole, and the first one waits until it is taken", async (t) => {
  served(t, text(LINES));
  const take = await openTake("/home/takes/a.take");
  assert.deepEqual(take.header, { take: 1, sound: null });
  assert.deepEqual([await take.peek(), await take.peek()], [LINES[0], LINES[0]]);
  assert.deepEqual(await rest(take), LINES);
  assert.equal(await take.peek(), null);
});
test("a take is read again from its first line, from the middle or the end", async (t) => {
  served(t, text(LINES), 1000);
  const take = await openTake("/home/takes/a.take");
  take.skip(await take.peek());
  await take.rewind();
  assert.deepEqual(await rest(take), LINES);
  await take.rewind();
  assert.deepEqual(await rest(take), LINES);
});
test("a last line cut short, as a crash leaves it, is left out; one without its line end is not", async (t) => {
  const fetching = served(t, `${text(LINES)}{"us":4,"no`);
  assert.deepEqual(await rest(await openTake("/home/takes/a.take")), LINES);
  fetching.mock.restore();
  served(t, `${text(LINES)}{"us":4}`);
  assert.deepEqual(await rest(await openTake("/home/takes/a.take")), [...LINES, { us: 4 }]);
});
test("a take that is gone or empty says so", async (t) => {
  const fetching = t.mock.method(globalThis, "fetch", async () => new Response("Not found", { status: 404 }));
  await assert.rejects(openTake("/home/takes/a.take"), /the take is missing/);
  fetching.mock.restore();
  served(t, "");
  await assert.rejects(openTake("/home/takes/a.take"), /the take is empty/);
});
