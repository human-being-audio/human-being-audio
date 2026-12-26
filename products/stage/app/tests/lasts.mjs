// What a long night does to the real app: the graphics process dies, the computer sleeps, a scene never finishes
// loading, and a take is longer than a string or a buffer can hold.
import { _electron as electron } from "playwright";
import assert from "node:assert/strict";
import { once } from "node:events";
import { createWriteStream } from "node:fs";
import fs from "node:fs/promises";
import os from "node:os";
import path from "node:path";
import { BufferSource, Input, MP4 } from "mediabunny";

const here = path.join(import.meta.dirname, "..");
const home = await fs.mkdtemp(path.join(os.tmpdir(), "stage-home-"));
const data = await fs.mkdtemp(path.join(os.tmpdir(), "stage-data-"));
const SCENES = "/home/library/scenes";
for (const folder of ["sets", "takes", "library/scenes", "library/cuts"]) await fs.mkdir(path.join(home, folder), { recursive: true });
const scene = (name, body) => fs.writeFile(path.join(home, `library/scenes/${name}.html`), `<!doctype html><script type="application/json" id="scene">{"name":"${name}"}</script><body style="background:#46c">${body}`);
await scene("plain", "");
await scene("stuck", "<script>window.ready = new Promise(() => {});</script>");
const layers = (back, front) => [{ name: "Back", cutBeats: 2, scenes: { 60: `${SCENES}/${back}.html` } }, { name: "Front", cutBeats: 2, scenes: front ? { 60: `${SCENES}/${front}.html` } : {} }];
const setOf = (name, ...scenes) => ({ name, cut: null, look: null, layers: layers(...scenes) });
await fs.writeFile(path.join(home, "sets/a-plain.json"), JSON.stringify(setOf("Plain", "plain")));
await fs.writeFile(path.join(home, "sets/b-stuck.json"), JSON.stringify(setOf("Stuck", "plain", "stuck")));

const software = process.env.STAGE_SOFTWARE ? ["--enable-unsafe-webgpu", "--use-webgpu-adapter=swiftshader", "--use-angle=swiftshader"] : [];
const app = await electron.launch({ args: ["--use-mock-keychain", ...software, here], env: { ...process.env, STAGE_HOME: home, STAGE_DATA: data } });
const page = await app.firstWindow();
const engine = () => page.frames().find((frame) => frame.url().startsWith("stage://output/index.html"));
const until = async (what, seconds, ask) => {
  for (const end = Date.now() + seconds * 1000; Date.now() < end; await new Promise((resolve) => setTimeout(resolve, 100))) {
    if (await Promise.race([ask().catch(() => false), new Promise((resolve) => setTimeout(resolve, 2000, false))])) return;
  }
  throw new Error(`${what}: not within ${seconds} seconds`);
};
// The picture is on when its last frame has light in it and its clock is running.
const playing = async () => {
  const look = () => engine().evaluate(async () => ({ beat: window.layersAt().beat, lit: (await window.hashFrame()).litFraction }));
  const first = await look();
  await new Promise((resolve) => setTimeout(resolve, 200));
  const second = await look();
  return second.beat > first.beat && second.lit > 0.1;
};
const mark = () => engine().evaluate(() => { window.before = true; });
const replaced = () => engine().evaluate(() => window.before === undefined);

const failures = [];
const check = async (name, body) => {
  const started = Date.now();
  try { await body(); console.log(`ok   ${name} (${((Date.now() - started) / 1000).toFixed(1)} s)`); } catch (error) { failures.push(name); console.log(`FAIL ${name}\n     ${String(error.message).split("\n").join("\n     ")}`); }
};

try {
  await until("the first picture", 30, playing);
  await check("the picture comes back when the graphics process dies", async () => {
    await mark();
    await app.evaluate(({ app: stage }) => process.kill(stage.getAppMetrics().find(({ type }) => type === "GPU").pid, "SIGKILL"));
    await until("a new picture", 20, async () => (await replaced()) && playing());
  });
  await check("the picture is made again when the computer wakes", async () => {
    await mark();
    await app.evaluate(({ powerMonitor }) => { powerMonitor.emit("resume"); });
    await until("a new picture", 20, async () => (await replaced()) && playing());
  });
  await check("a scene that never finishes loading plays empty, by name, and the rest of the set plays", async () => {
    await page.evaluate(() => window.stage.call("set:open", { file: "b-stuck.json" }));
    await page.reload();
    await until("the set", 20, playing);
    await until("its name", 5, async () => /stuck\.html did not load/.test(await page.locator(".problems").textContent()));
  });
  await check("a take whose lines are longer than a string can be is exported whole, sound and all", async () => {
    const RATE = 48000, BLOCK = 480, BLOCKS = 300;
    const sound = { id: "mix", file: "long.wav", rate: RATE, channels: 2, frame: 0 };
    const lines = createWriteStream(path.join(home, "takes/long.take"));
    lines.write(`${JSON.stringify({ take: 1, set: { file: "a-plain.json", ...setOf("Plain", "plain") }, sound })}\n`);
    const padding = "x".repeat(2 ** 21);
    for (let n = 0; n < BLOCKS; n += 1) {
      const line = { id: "mix", role: 5, us: 1e15 + n * 1e4, ppq: n * 0.02, bpm: 120, playing: true, sig: [4, 4], level: 0.1, knobs: Array(8).fill(0.5), notes: [], held: [], frame: n * BLOCK, padding };
      if (!lines.write(`${JSON.stringify(line)}\n`)) await once(lines, "drain");
    }
    lines.end();
    await once(lines, "close");
    const wav = Buffer.alloc(44 + BLOCKS * BLOCK * 8);
    wav.write("RIFF", 0); wav.writeUInt32LE(wav.length - 8, 4); wav.write("WAVEfmt ", 8);
    wav.writeUInt32LE(16, 16); wav.writeUInt16LE(3, 20); wav.writeUInt16LE(2, 22); wav.writeUInt32LE(RATE, 24); wav.writeUInt32LE(RATE * 8, 28); wav.writeUInt16LE(8, 32); wav.writeUInt16LE(32, 34);
    wav.write("data", 36); wav.writeUInt32LE(wav.length - 44, 40);
    for (let n = 0; n < BLOCKS * BLOCK; n += 1) for (const channel of [0, 1]) wav.writeFloatLE(0.5 * Math.sin((2 * Math.PI * 440 * n) / RATE), 44 + n * 8 + channel * 4);
    await fs.writeFile(path.join(home, "takes/long.wav"), wav);

    const done = await page.evaluate(() => window.stage.call("take:export", { take: "long", height: 360, fps: 30 }).catch((error) => ({ error: String(error) })));
    assert.equal(done.error, undefined);
    assert.equal(done.frames, 90);
    const video = new Input({ formats: [MP4], source: new BufferSource(await fs.readFile(done.file)) });
    const [picture, heard] = [await video.getPrimaryVideoTrack(), await video.getPrimaryAudioTrack()];
    assert.equal((await picture.computePacketStats()).packetCount, 90);
    assert.ok(Math.abs((await heard.computeDuration()) - 3) < 0.1, `${await heard.computeDuration()} seconds of sound`);
    assert.deepEqual(await fs.readdir(path.join(home, "exports")), ["long 360p30.mp4"]);
  });
} finally {
  await app.close();
  for (const folder of [home, data]) await fs.rm(folder, { recursive: true, force: true });
}
process.exit(failures.length ? 1 : 0);
