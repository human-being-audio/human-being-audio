// The hub's sound streams, as the plug-ins open and close them, and what a take keeps of them.
import test from "node:test";
import assert from "node:assert/strict";
import fsSync from "node:fs";
import fs from "node:fs/promises";
import net from "node:net";
import os from "node:os";
import path from "node:path";
import { startHub } from "../main/hub.mjs";

const settled = () => new Promise((resolve) => setTimeout(resolve, 60));

async function open(t) {
  const folder = await fs.mkdtemp(path.join(os.tmpdir(), "stage-hub-"));
  const file = path.join(folder, "hub.json");
  const ended = [];
  const hub = await startHub(file, () => {}, (why) => ended.push(why));
  t.after(async () => { await hub.stop(); await fs.rm(folder, { recursive: true, force: true }); });
  const { soundPort, token } = JSON.parse(await fs.readFile(file, "utf8"));
  const stream = async (rate, frame) => {
    const socket = net.connect(soundPort, "127.0.0.1");
    socket.write(`${JSON.stringify({ token, id: "song", sound: { channels: 2, frame, rate } })}\n`);
    await settled();
    return { play: async (frames, value) => { socket.write(Buffer.from(new Float32Array(frames * 2).fill(value).buffer)); await settled(); }, close: async () => { socket.end(); await settled(); } };
  };
  const wav = async (name) => { const bytes = await fs.readFile(path.join(folder, `${name}.wav`)); return { sized: bytes.readUInt32LE(4) === bytes.length - 8 && bytes.readUInt32LE(40) === bytes.length - 44, rate: bytes.readUInt32LE(24), values: [...new Set(new Float32Array(bytes.buffer.slice(bytes.byteOffset + 44, bytes.byteOffset + bytes.length)))], frames: (bytes.length - 44) / 8 }; };
  const header = async (name) => JSON.parse((await fs.readFile(path.join(folder, `${name}.take`), "utf8")).split("\n")[0]);
  return { hub, file, folder, stream, wav, header, ended };
}

test("a take recorded after the sample rate changed has the new rate", async (t) => {
  const { hub, folder, stream, wav, header } = await open(t);
  const before = await stream(48000, 0);
  await before.play(100, 0.25);
  await before.close();
  const after = await stream(96000, 100);
  await hub.record(folder, "a", "song");
  await after.play(200, 0.5);
  await hub.finish();
  assert.deepEqual((await header("a")).sound, { id: "song", file: "a.wav", rate: 96000, channels: 2, frame: 100 });
  assert.deepEqual(await wav("a"), { sized: true, rate: 96000, values: [0.5], frames: 200 });
});
test("a stream that closes late does not take the new one with it", async (t) => {
  const { hub, folder, stream, wav } = await open(t);
  const before = await stream(48000, 0);
  const after = await stream(96000, 0);
  await before.close();
  await hub.record(folder, "a", "song");
  await after.play(50, 0.5);
  await hub.finish();
  assert.equal((await wav("a")).rate, 96000);
});
test("a take holds sound at one rate: it ends where the rate changes", async (t) => {
  const { hub, folder, stream, wav } = await open(t);
  const first = await stream(48000, 0);
  await hub.record(folder, "a", "song");
  await first.play(100, 0.25);
  await first.close();
  const second = await stream(96000, 100);
  await second.play(200, 0.5);
  await second.close();
  const third = await stream(48000, 300);
  await third.play(100, 0.75);
  await hub.finish();
  assert.deepEqual(await wav("a"), { sized: true, rate: 48000, values: [0.25], frames: 100 });
});
test("a hub that stops while recording finishes the take", async (t) => {
  const { hub, folder, stream, wav } = await open(t);
  const playing = await stream(48000, 0);
  await hub.record(folder, "a", "song");
  await playing.play(100, 0.25);
  await hub.stop();
  assert.deepEqual(await wav("a"), { sized: true, rate: 48000, values: [0.25], frames: 100 });
  assert.equal(hub.recording, null);
});
test("a hub that stops takes away its own address, never another's", async (t) => {
  const { hub, file } = await open(t);
  const second = await startHub(file, () => {});
  t.after(() => second.stop());
  const written = await fs.readFile(file, "utf8");
  await hub.stop();
  assert.equal(await fs.readFile(file, "utf8"), written);
  await second.stop();
  await assert.rejects(fs.access(file));
});
test("a take that cannot be written is refused, and leaves nothing behind", async (t) => {
  const { hub, folder, stream } = await open(t);
  await stream(48000, 0);
  const takes = path.join(folder, "takes");
  await fs.mkdir(path.join(takes, "a.wav"), { recursive: true });
  await assert.rejects(hub.record(takes, "a", "song"), /EISDIR/);
  assert.equal(hub.recording, null);
  assert.deepEqual(await fs.readdir(takes), ["a.wav"]);
});
test("a disk that fills ends the take, keeps what was written and says why", async (t) => {
  const { hub, folder, stream, wav, header, ended } = await open(t);
  const playing = await stream(48000, 0);
  const made = t.mock.method(fsSync, "createWriteStream");
  await hub.record(folder, "a", "song");
  await playing.play(100, 0.25);
  const [events] = made.mock.calls.map((call) => call.result);
  events.destroy(new Error("ENOSPC: no space left on device"));
  await settled();
  await playing.play(100, 0.5);
  assert.deepEqual(ended, ["ENOSPC: no space left on device"]);
  assert.equal(hub.recording, null);
  assert.equal((await hub.finish()).seconds, 100 / 48000);
  assert.equal((await header("a")).take, 1);
  assert.deepEqual(await wav("a"), { sized: true, rate: 48000, values: [0.25], frames: 100 });
});
test("finishing twice, or with nothing recorded, gives the last take", async (t) => {
  const { hub, folder } = await open(t);
  assert.equal(await hub.finish(), null);
  await hub.record(folder, "a", null);
  const [first, second] = await Promise.all([hub.finish(), hub.finish()]);
  assert.deepEqual([first, second], [{ lines: 0, seconds: null }, { lines: 0, seconds: null }]);
});
test("the hub names the take it is recording", async (t) => {
  const { hub, folder } = await open(t);
  assert.equal(hub.recording, null);
  await hub.record(folder, "a", null);
  assert.equal(hub.recording, "a");
  await hub.finish();
  assert.equal(hub.recording, null);
});
