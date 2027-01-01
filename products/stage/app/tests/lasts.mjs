// What a long night does to the real app: the graphics process dies, the computer sleeps, a scene never finishes
// loading or drawing, the page is loaded again part way through a take or an export, and a take is longer than a string
// or a buffer can hold.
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
await scene("endless", '<script>addEventListener("frame", ({ detail }) => { while (detail.beat > 0.5); });</script>');
await scene("stuck", "<script>window.ready = new Promise(() => {});</script>");
const layers = (back, front) => [{ name: "Back", cutBeats: 2, scenes: { 60: `${SCENES}/${back}.html` } }, { name: "Front", cutBeats: 2, scenes: front ? { 60: `${SCENES}/${front}.html` } : {} }];
const setOf = (name, ...scenes) => ({ name, cut: null, look: null, layers: layers(...scenes) });
await fs.writeFile(path.join(home, "sets/a-plain.json"), JSON.stringify(setOf("Plain", "plain")));
await fs.writeFile(path.join(home, "sets/b-stuck.json"), JSON.stringify(setOf("Stuck", "plain", "stuck")));

const software = process.env.STAGE_SOFTWARE ? ["--enable-unsafe-webgpu", "--use-webgpu-adapter=swiftshader", "--use-angle=swiftshader"] : [];
const app = await electron.launch({ args: ["--use-mock-keychain", ...software, here], env: { ...process.env, ANTHROPIC_API_KEY: "sk-ant-test", STAGE_HOME: home, STAGE_DATA: data } });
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
  await check("Escape discards the set name, Enter and leaving the field save it", async () => {
    const field = page.getByLabel("Set name");
    const saved = async () => JSON.parse(await fs.readFile(path.join(home, "sets/a-plain.json"), "utf8")).name;
    await field.fill("Discard this");
    await field.press("Escape");
    assert.equal(await page.evaluate(async () => (await window.stage.call("set:get")).name), "Plain");
    assert.equal(await field.inputValue(), "Plain");
    assert.equal(await saved(), "Plain");
    await field.fill("  Room  ");
    await field.press("Enter");
    await until("Enter saves the name", 5, async () => (await saved()) === "Room" && (await field.inputValue()) === "Room");
    await field.fill(" Room ");
    await field.press("Tab");
    assert.equal(await field.inputValue(), "Room");
    await field.fill("Plain");
    await field.press("Tab");
    await until("Tab saves the name", 5, async () => (await saved()) === "Plain");
  });
  await check("a layer fills the last playable gap and leaves a full layer unchanged", async () => {
    const full = setOf("Full", "plain");
    const scenes = full.layers[0].scenes;
    for (let note = 60; note <= 127; ++note) if (note !== 75) scenes[note] = scenes[60];
    const file = path.join(home, "sets/full.json");
    await fs.writeFile(file, JSON.stringify(full));
    try {
      const saved = await page.evaluate(async () => {
        await window.stage.call("set:open", { file: "full.json" });
        const add = { layer: 0, url: "/home/library/scenes/plain.html" };
        await window.stage.call("set:assign", add);
        await window.stage.call("set:assign", add);
        await window.stage.call("set:assign", { ...add, note: 128 });
        return (await window.stage.call("set:get")).layers[0].scenes;
      });
      scenes[75] = scenes[60];
      assert.deepEqual(saved, scenes);
      assert.deepEqual(JSON.parse(await fs.readFile(file, "utf8")).layers[0].scenes, scenes);
      await page.reload();
      await page.getByText("Layer full. Choose another layer to add a scene.").waitFor({ timeout: 5000 });
      assert.equal(await page.getByLabel("Add a scene to Back").count(), 0);
      const prompt = page.locator(".prompt input").first();
      await prompt.waitFor({ timeout: 5000 });
      assert.ok(await prompt.isDisabled());
      const pads = page.locator(".pad[aria-pressed]");
      await pads.first().click();
      assert.ok(await page.getByLabel("Change plain").isEnabled());
      await pads.nth(1).click();
      assert.ok(await page.getByLabel("Make a cut from plain to plain").isEnabled());
      await page.getByRole("button", { name: "Library" }).click();
      const tile = page.getByRole("button", { name: "plain, add to Back", exact: true });
      await tile.waitFor({ timeout: 5000 });
      assert.ok(await tile.isDisabled());
      await page.locator(".layer-name").nth(1).click();
      assert.ok(await page.getByRole("button", { name: "plain, add to Front", exact: true }).isEnabled());
    } finally {
      await page.evaluate(() => window.stage.call("set:open", { file: "a-plain.json" }));
      await fs.rm(file);
      await page.reload();
      await until("the original set", 20, playing);
    }
  });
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
  await check("of two sets opened quickly, the last asked for is the one open", async () => {
    await fs.writeFile(path.join(home, "sets/c-slow.json"), JSON.stringify({ ...setOf("Slow", "plain"), padding: "x".repeat(2 ** 26) }));
    const answers = await page.evaluate(async () => {
      const order = [], open = (file) => window.stage.call("set:open", { file }).then((set) => order.push(set.file));
      await Promise.all([open("c-slow.json"), open("a-plain.json")]);
      return [...order, (await window.stage.call("set:get")).file];
    });
    await fs.rm(path.join(home, "sets/c-slow.json"));
    assert.deepEqual(answers, ["c-slow.json", "a-plain.json", "a-plain.json"]);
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
  // A second and a half of note 60 on the first layer.
  const takeOf = (name) => fs.writeFile(path.join(home, `takes/${name}.take`), [
    { take: 1, set: { file: "a-plain.json", ...setOf("Plain", name) }, sound: null },
    ...Array.from({ length: 31 }, (_, n) => ({ id: "one", role: 1, us: 1e15 + n * 5e4, ppq: n * 0.1, bpm: 120, playing: true, sig: [4, 4], level: 0.1, knobs: Array(8).fill(0.5), notes: n ? [] : [[1, 60, 1, 1, 0, 1e15]], held: [[60, 1, 0]] })),
  ].map((line) => `${JSON.stringify(line)}\n`).join(""));
  await Promise.all([takeOf("plain"), takeOf("endless")]);
  const sheet = page.locator(".sheet");
  const shows = (what, seconds) => until(what, seconds, async () => (await sheet.locator(".row code").textContent()).includes(what));
  const exportIt = async (take) => {
    if (!(await sheet.isVisible())) await page.locator("nav button", { hasText: "Export" }).click();
    await sheet.locator(".choice", { hasText: take }).click();
    await sheet.getByRole("button", { name: "Export" }).click();
  };
  await check("a take rounds into the next minute without showing 60 seconds", async () => {
    const sound = { file: "minute.wav", channels: 1, rate: 48000 };
    await fs.writeFile(path.join(home, "takes/minute.take"), JSON.stringify({ take: 1, sound }));
    await fs.writeFile(path.join(home, "takes/minute.wav"), Buffer.alloc(44 + 4 * 48000 * 59.75));
    await page.locator("nav button", { hasText: "Export" }).click();
    assert.equal(await sheet.locator(".choice", { hasText: "minute" }).locator("code").textContent(), "1:00");
    assert.equal(await sheet.locator(".choice", { hasText: "plain" }).locator("code").textContent(), "no sound");
  });
  await check("an export that never ends can be stopped, and the sheet goes on to the next", async () => {
    await exportIt("endless");
    await shows("Exporting", 5);
    await new Promise((resolve) => setTimeout(resolve, 3000));
    const frozen = await sheet.locator(".choice input, .segments button").evaluateAll((controls) => controls.every((control) => control.matches(":disabled")));
    await sheet.getByRole("button", { name: "Stop" }).click({ timeout: 3000 });
    await shows("Stopped.", 5);
    await exportIt("plain");
    await shows(" MB", 30);
    assert.ok((await fs.readdir(path.join(home, "exports"))).includes("plain 1080p60.mp4"));
    assert.match(await sheet.locator(".row code").textContent(), /60 fps/);
    await sheet.getByRole("button", { name: "30", exact: true }).click();
    assert.equal(await sheet.locator(".row code").textContent(), "");
    assert.equal(await sheet.getByRole("button", { name: "Export" }).count(), 1);
    assert.ok(frozen, "keep the take, size and frame rate fixed while exporting");
    assert.deepEqual((await fs.readdir(path.join(home, ".drafts"))).filter((name) => name.endsWith(".mp4")), []);
  });
  await check("an export its page forgot does not keep the next one out", async () => {
    await page.reload();
    await exportIt("endless");
    await shows("Exporting", 5);
    await page.reload();
    await exportIt("plain");
    await shows(" MB", 30);
  });
  await check("a page loaded again still shows the take being recorded, and can finish it", async () => {
    const { name } = await page.evaluate(() => window.stage.call("take:record", { soundId: null }));
    await new Promise((resolve) => setTimeout(resolve, 1200));
    await page.reload();
    const button = page.locator("nav button").first();
    await until("the running clock", 5, async () => (await button.getAttribute("aria-pressed")) === "true" && /^0:0[1-9]$/.test(await button.textContent()));
    await button.click({ timeout: 3000 });
    await until("Record", 5, async () => (await button.textContent()) === "Record");
    assert.equal((await page.evaluate(() => window.stage.call("take:list"))).find((take) => take.name === name).recording, false);
  });
} finally {
  await app.close();
  for (const folder of [home, data]) await fs.rm(folder, { recursive: true, force: true });
}
process.exit(failures.length ? 1 : 0);
