// Long files, as the output page reads them and the export writes them: in pieces, whatever their size.
import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs/promises";
import os from "node:os";
import path from "node:path";
import { fileResponse, openVideo, saveFile } from "../main/files.mjs";
import { wavHeader } from "../main/hub.mjs";
import { openLibrary } from "../main/library.mjs";

const folder = async (t) => {
  const made = await fs.mkdtemp(path.join(os.tmpdir(), "stage-files-"));
  t.after(() => fs.rm(made, { recursive: true, force: true }));
  return made;
};
// `size` bytes on paper: the disk holds only the text at its start.
async function sparse(file, start, size) {
  await fs.writeFile(file, start);
  await fs.truncate(file, size);
}
const LONG = 5 * 2 ** 30;

test("the header of a take longer than any string is read", async (t) => {
  const library = await openLibrary(await folder(t), path.join(import.meta.dirname, "../starter"));
  await sparse(library.file("takes", "long.take"), '{"take":1,"set":{"name":"Long"},"sound":null}\n', LONG);
  assert.deepEqual((await library.takeHeader("long")).set, { name: "Long" });
});
test("any part of a file longer than any buffer is served, and only that part is read", async (t) => {
  const file = path.join(await folder(t), "long.wav");
  await sparse(file, "RIFF", LONG);
  const handle = await fs.open(file, "r+");
  await handle.write("the end", LONG - 7);
  await handle.close();
  const whole = await fileResponse(file, null);
  assert.deepEqual([whole.status, whole.headers.get("content-length")], [200, String(LONG)]);
  const reader = whole.body.getReader();
  assert.equal(new TextDecoder().decode((await reader.read()).value.subarray(0, 4)), "RIFF");
  await reader.cancel();
  const part = await fileResponse(file, `bytes=${LONG - 7}-`);
  assert.deepEqual([part.status, part.headers.get("content-range"), await part.text()], [206, `bytes ${LONG - 7}-${LONG - 1}/${LONG}`, "the end"]);
  assert.equal(await (await fileResponse(file, "bytes=0-3")).text(), "RIFF");
  assert.equal((await fileResponse(file, `bytes=${LONG}-`)).status, 416);
});
test("a file that is gone, a folder and an address outside are not found; an empty file is empty", async (t) => {
  const here = await folder(t);
  for (const missing of [null, here, path.join(here, "gone")]) assert.equal((await fileResponse(missing, null)).status, 404);
  await fs.writeFile(path.join(here, "empty"), "");
  assert.equal(await (await fileResponse(path.join(here, "empty"), null)).text(), "");
});
test("a video is written in pieces, in any order, and takes its name once it is whole", async (t) => {
  const here = await folder(t), draft = path.join(here, "draft"), file = path.join(here, "a.mp4");
  await fs.writeFile(file, "the last export");
  const video = await openVideo(draft, file);
  await video.write(4, Buffer.from("video"));
  await video.write(0, Buffer.from("head"));
  assert.equal(await fs.readFile(file, "utf8"), "the last export");
  await video.keep();
  assert.equal(await fs.readFile(file, "utf8"), "headvideo");
  assert.deepEqual(await fs.readdir(here), ["a.mp4"]);
});
test("an export that fails leaves nothing, and the last video as it was", async (t) => {
  const here = await folder(t), file = path.join(here, "a.mp4");
  await fs.writeFile(file, "the last export");
  const video = await openVideo(path.join(here, "draft"), file);
  await video.write(0, Buffer.from("half"));
  await video.drop();
  assert.deepEqual([await fs.readdir(here), await fs.readFile(file, "utf8")], [["a.mp4"], "the last export"]);
});
test("a take with more sound than a WAV header can count is finished all the same", () => {
  assert.equal(wavHeader(48000, 2, 1000).readUInt32LE(40), 1000);
  const long = wavHeader(48000, 2, LONG);
  assert.deepEqual([long.readUInt32LE(4), long.readUInt32LE(40)], [0xffffffff, 0xffffffff]);   // read to the file's end
});
test("a save replaces the file whole, saves of one file take turns, and one that fails leaves the file as it was", async (t) => {
  const folder = await fs.mkdtemp(path.join(os.tmpdir(), "stage-save-"));
  t.after(() => fs.rm(folder, { recursive: true, force: true }));
  const file = path.join(folder, "a.json");
  for (let n = 0; n < 300; n += 1) {
    const last = JSON.stringify({ n });
    await Promise.all([saveFile(file, JSON.stringify({ n, more: "x".repeat(n * 40) })), saveFile(file, last)]);
    assert.equal(await fs.readFile(file, "utf8"), last);
  }
  await assert.rejects(saveFile(file, Symbol("not text")));
  assert.equal(await fs.readFile(file, "utf8"), '{"n":299}');
  await saveFile(file, "after");
  assert.equal(await fs.readFile(file, "utf8"), "after");
  assert.deepEqual(await fs.readdir(folder), ["a.json"]);
});
