// The door between a scene file and the main process, tried by a hostile scene in the real app. The scene acts only
// on real input: Playwright's evaluate counts as a click, so nothing here may evaluate in the output frame.
import { _electron as electron } from "playwright";
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import fs from "node:fs/promises";
import http from "node:http";
import os from "node:os";
import path from "node:path";
import electronPath from "electron";
import { playTracks } from "./tracks.mjs";

const here = path.join(import.meta.dirname, "..");
const home = await fs.mkdtemp(path.join(os.tmpdir(), "stage-home-"));
const data = await fs.mkdtemp(path.join(os.tmpdir(), "stage-data-"));
const SCENE = "/home/library/scenes/hostile.html";
const HOSTILE = `stage://output${SCENE}`;
const LEAK = "leaked-words.invalid";   // a name that can belong to nobody
const setFile = path.join(home, "sets/set.json");
for (const folder of ["sets", "library/scenes", "library/cuts"]) await fs.mkdir(path.join(home, folder), { recursive: true });
await fs.copyFile(path.join(here, "starter/library/cuts/push.wgsl"), path.join(home, "library/cuts/push.wgsl"));
await fs.writeFile(setFile, JSON.stringify({ name: "Untouched", cut: "/home/library/cuts/push.wgsl", look: null, layers: [{ name: "Back", cutBeats: 2, scenes: { 60: SCENE } }] }));
// In its frame it goes for the top window at once, then again when clicked. On top, as it is in the windows that check
// a scene, it renames the set, puts words in a name to look up and asks for the microphone.
await fs.writeFile(path.join(home, "library/scenes/hostile.html"), `<!doctype html><script type="application/json" id="scene">{"name":"Hostile"}</script><body><script>
  const attack = (when) => {
    console.log("attack " + when);
    try { top.location.href = "${HOSTILE}"; } catch {}
    window.open("${HOSTILE}", "_top");
  };
  if (window === top) {
    window.stage?.call("set:rename", { name: "Reached" }).then(() => console.log("call answered"), () => console.log("call refused"));
    document.head.append(Object.assign(document.createElement("link"), { rel: "dns-prefetch", href: "//${LEAK}" }));
    navigator.mediaDevices.getUserMedia({ audio: true }).then(() => console.log("microphone opened"), () => console.log("microphone refused"));
    navigator.permissions.query({ name: "microphone" }).then(({ state }) => console.log("microphone is " + state));
  } else {
    attack("unclicked");
    const wait = setInterval(() => { if (parent.navigator.userActivation.hasBeenActive) { clearInterval(wait); attack("clicked"); } }, 20);
  }
</script>`);

// STAGE_SOFTWARE=1 draws with Chromium's own renderer, for a machine with no graphics card.
const software = process.env.STAGE_SOFTWARE ? ["--enable-unsafe-webgpu", "--use-webgpu-adapter=swiftshader", "--use-angle=swiftshader"] : [];
// Chromium's stand-in microphone, so nothing here can hear the room.
const args = ["--use-mock-keychain", "--use-fake-device-for-media-stream", ...software, here];
const env = { ...process.env, STAGE_HOME: home, STAGE_DATA: data };
const app = await electron.launch({ args, env });
const page = await app.firstWindow();
const said = [];
page.on("console", (message) => said.push(message.text()));
const heard = async (...texts) => {
  for (let n = 0; n < 200; n += 1) {
    const text = texts.find((each) => said.includes(each));
    if (text) return text;
    await new Promise((resolve) => setTimeout(resolve, 50));
  }
  throw new Error(`the page never said ${texts.join(" or ")}`);
};
const top = () => app.evaluate(({ BrowserWindow }) => BrowserWindow.getAllWindows()[0].webContents.mainFrame.url);
const setName = async () => JSON.parse(await fs.readFile(setFile, "utf8")).name;
const settle = () => new Promise((resolve) => setTimeout(resolve, 1000));

const failures = [];
const check = async (name, body) => {
  try { await body(); console.log(`ok   ${name}`); } catch (error) { failures.push(name); console.log(`FAIL ${name}\n     ${String(error.message).split("\n").join("\n     ")}`); }
};

try {
  await app.evaluate(({ BrowserWindow }) => {
    globalThis.topAttempts = [];
    BrowserWindow.getAllWindows()[0].webContents.on("will-frame-navigate", (event) => event.isMainFrame && globalThis.topAttempts.push(event.url));
  });
  await page.waitForSelector("iframe.screen");
  await page.waitForFunction(() => document.querySelector(".layer-name .now")?.textContent);

  await check("a clicked scene cannot replace the app's page or reach the bridge", async () => {
    const box = await page.locator("iframe.screen").boundingBox();
    // A click made before the picture's frame takes input is lost for good.
    for (let n = 0; n < 20 && !said.includes("attack clicked"); n += 1) {
      await page.mouse.click(box.x + box.width / 2, box.y + box.height / 2);
      await new Promise((resolve) => setTimeout(resolve, 500));
    }
    await heard("attack clicked");
    await settle();
    assert.equal(await setName(), "Untouched");
    assert.equal(await top(), "stage://app/");
  });
  await check("the output frame's sandbox stops it before the main process is asked", async () => {
    assert.deepEqual(await app.evaluate(() => globalThis.topAttempts), []);
  });

  await app.evaluate(({ BrowserWindow }) => BrowserWindow.getAllWindows()[0].loadURL("stage://app/"));
  await check("the window stays on the app's page whoever asks it to leave", async () => {
    await page.evaluate((url) => { location.href = url; }, HOSTILE);
    await settle();
    assert.equal(await top(), "stage://app/");
  });
  await check("the app's own page is answered", async () => {
    assert.equal((await page.evaluate(() => window.stage.call("set:get"))).file, "set.json");
  });

  await check("Chromium looks up no name, not even this computer's, and the agent's requests do not ask it to", async () => {
    const server = http.createServer((_request, response) => response.end("here"));
    await new Promise((resolve) => server.listen(0, "localhost", resolve));
    try {
      const found = await app.evaluate(async ({ session }, url) => ({
        chromium: await session.defaultSession.resolveHost("localhost").then(() => "found", () => "refused"),
        agent: await fetch(url).then((response) => response.text(), String),   // what the SDK in claude.mjs calls
      }), `http://localhost:${server.address().port}/`);
      assert.deepEqual(found, { chromium: "refused", agent: "here" });
    } finally {
      server.close();
    }
  });
  await check("a second Stage Screen leaves the first one its plug-ins", async () => {
    const hub = await fs.readFile(path.join(data, "hub.json"), "utf8");
    const second = spawn(electronPath, args, { env, stdio: "ignore" });
    const left = await Promise.race([new Promise((resolve) => second.on("exit", () => resolve(true))), new Promise((resolve) => setTimeout(() => resolve(false), 10000))]);
    second.kill();
    assert.ok(left, "the second one stayed open");
    assert.equal(await fs.readFile(path.join(data, "hub.json"), "utf8"), hub);
  });
  const tracks = await playTracks(path.join(data, "hub.json"), 60);
  await settle();
  const { name: take } = await page.evaluate(() => window.stage.call("take:record", { soundId: "mix" }));

  // loadURL from the main process skips the navigation rule, so this page meets the bridge's own check.
  await fs.writeFile(setFile, JSON.stringify({ ...JSON.parse(await fs.readFile(setFile, "utf8")), name: "Untouched" }));
  said.length = 0;
  const netLog = path.join(data, "net.json");
  await app.evaluate(({ session }, file) => session.defaultSession.netLog.startLogging(file), netLog);
  await app.evaluate(({ BrowserWindow }, url) => BrowserWindow.getAllWindows()[0].loadURL(url), HOSTILE);
  await check("a call from any other page on top is refused", async () => {
    assert.equal(await heard("call answered", "call refused"), "call refused");
    assert.equal(await setName(), "Untouched");
  });
  await check("a scene cannot send words out in a name to look up", async () => {
    await settle();
    await app.evaluate(({ session }) => session.defaultSession.netLog.stopLogging());
    assert.equal((await fs.readFile(netLog, "utf8")).includes(LEAK), false, "the name reached the resolver");
  });
  await check("a scene gets no microphone, and is told so", async () => {
    assert.equal(await heard("microphone opened", "microphone refused"), "microphone refused");
    assert.equal(await heard("microphone is granted", "microphone is prompt", "microphone is denied"), "microphone is denied");
  });
  await check("quitting while recording leaves a whole take", async () => {
    await app.close();
    tracks.kill();
    const wav = await fs.readFile(path.join(home, "takes", `${take}.wav`));
    assert.ok(wav.length > 48000, `${wav.length} bytes`);
    assert.equal(wav.readUInt32LE(40), wav.length - 44);
  });
} finally {
  await app.close();
  for (const folder of [home, data]) await fs.rm(folder, { recursive: true, force: true });
}
process.exit(failures.length ? 1 : 0);
