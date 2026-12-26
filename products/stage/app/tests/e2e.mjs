// End to end, in the real app: start it on an empty home folder, look at what it shows, then drive
// it: play tracks into it, record and export a take, sign in, make a scene and manage sets.
// Screenshots go to out/. STAGE_HIDDEN=1 keeps the window off the screen.
//   The tracks are stand-ins (tracks.mjs) and the app's data folder is a throwaway one.
//   HOST=../build/dev/tests/stage-host   the real plug-ins play instead, in the stand-in DAW
//   DAW=1                                a real DAW is already playing them
// Real plug-ins look for the app in its real data folder, so those two use it.
//   The agent talks to a stand-in for Anthropic's API (anthropic.mjs).
//   AGENT=1   it talks to the real one, with whatever sign-in it finds, and spends on it
import { _electron as electron } from "playwright";
import { spawn } from "node:child_process";
import dgram from "node:dgram";
import fs from "node:fs/promises";
import os from "node:os";
import path from "node:path";
import { fakeAnthropic } from "./anthropic.mjs";
import { playTracks } from "./tracks.mjs";

const here = path.join(import.meta.dirname, "..");
const out = path.join(here, "out");
const home = await fs.mkdtemp(path.join(os.tmpdir(), "stage-home-"));
await fs.mkdir(out, { recursive: true });

const real = Boolean(process.env.HOST || process.env.DAW);
const data = real ? null : await fs.mkdtemp(path.join(os.tmpdir(), "stage-data-"));

// What the stand-in writer says: a scene that breaks a rule, the edit that mends it, then it is done.
const example = /```html\n(<!doctype html>[\s\S]*?)```/.exec(await fs.readFile(path.join(here, "skill/SCENE.md"), "utf8"))[1];
const use = (id, name, input) => ({ content: [{ type: "tool_use", id, name, input }], stop_reason: "tool_use" });
const api = process.env.AGENT ? null : await fakeAnthropic({ turns: [
  use("one", "write", { html: example.replace("g.clearRect(", "Math.random(); g.clearRect(") }),
  use("two", "edit", { find: "Math.random(); ", replace: "" }),
  { content: [{ type: "text", text: "A ring that swells on every kick." }], stop_reason: "end_turn" },
] });
const env = { ...process.env, STAGE_HOME: home, ...(data && { STAGE_DATA: data }) };
if (api) {
  for (const name of ["ANTHROPIC_API_KEY", "ANTHROPIC_AUTH_TOKEN", "ANTHROPIC_PROFILE"]) delete env[name];
  Object.assign(env, { ANTHROPIC_BASE_URL: api.url, ANTHROPIC_CONFIG_DIR: path.join(home, "no-login") }, real && { ANTHROPIC_API_KEY: "sk-ant-test" });
}
// The mock keychain keeps a test's key out of the person's.
const launch = () => electron.launch({ args: ["--use-mock-keychain", here], env });
const app = await launch();
const page = await app.firstWindow();
const engine = () => page.frames().find((frame) => frame.url().startsWith("stage://output"));
const problems = [];
// The network checks below try to reach example.com on purpose; the refusals they log are the point.
const onPurpose = (text) => (text.match(/https:[^\s'"]+/g) ?? []).some((url) => URL.parse(url)?.hostname === "example.com");
page.on("console", (message) => message.type() === "error" && !onPurpose(message.text()) && !onPurpose(message.location().url) && problems.push(message.text()));
page.on("pageerror", (error) => problems.push(String(error)));
const shot = (name) => page.screenshot({ path: path.join(out, `${name}.png`) });
const report = {};

try {
  await page.waitForSelector(".pad img");
  await page.waitForTimeout(2500);
  report.pads = await page.locator(".pad img").count();
  report.outputErrors = await engine()?.evaluate(() => window.report && [...report.faults, ...report.errors]);
  await shot("01-idle");

  // A scene can borrow the engine page's fetch. Neither may reach the network, by any road.
  // WebRTC is the road a request filter cannot see, so a local UDP listener stands in for a STUN
  // server: if a single datagram arrives, WebRTC got out.
  const stun = dgram.createSocket("udp4");
  let datagrams = 0;
  stun.on("message", () => { datagrams += 1; });
  await new Promise((resolve) => stun.bind(0, "127.0.0.1", resolve));
  report.network = await engine().evaluate(async (stunPort) => {
    const tried = (attempt) => attempt.then(() => "reached", () => "blocked");
    const scene = [...document.querySelectorAll("iframe")][0].contentWindow;
    const peer = new RTCPeerConnection({ iceServers: [{ urls: `stun:127.0.0.1:${stunPort}` }] });
    peer.createDataChannel("out");
    await peer.setLocalDescription(await peer.createOffer());
    await new Promise((resolve) => setTimeout(resolve, 2500));
    peer.close();
    return {
      engineFetch: await tried(fetch("https://example.com/", { mode: "no-cors" })),
      sceneViaParent: await tried(scene.parent.fetch("https://example.com/", { mode: "no-cors" })),
      image: await new Promise((resolve) => { const image = new Image(); image.onload = () => resolve("reached"); image.onerror = () => resolve("blocked"); image.src = "https://example.com/favicon.ico"; }),
      ownFiles: await tried(fetch("/home/sets/night-drive.json").then((response) => response.ok || Promise.reject())),
    };
  }, stun.address().port);
  report.network.webrtc = datagrams ? "reached" : "blocked";
  stun.close();
  const { ownFiles, ...outside } = report.network;
  if (ownFiles !== "reached" || Object.values(outside).some((road) => road !== "blocked")) problems.push(`the output page's reach is ${JSON.stringify(report.network)}`);

  // A set is a file a person may have been given, and it names its scenes: only a scene file of theirs may load.
  report.sceneAddress = await engine().evaluate(async () => {
    const { loadScene } = await import("/host.js");
    const iframe = document.body.appendChild(document.createElement("iframe"));
    await Promise.race([loadScene(iframe, "javascript:void(parent.ranFromASet = true)").catch(() => {}), new Promise((resolve) => setTimeout(resolve, 1500))]);
    iframe.remove();
    return window.ranFromASet ? "ran" : "refused";
  });
  if (report.sceneAddress !== "refused") problems.push("a set's scene address ran as code in the output page");

  // A set opens on its first scene, with no plugin and no click.
  const showing = () => engine().evaluate(() => window.layersAt?.().layers.map((layer) => layer.to));
  report.opensOn = await showing();
  if (report.opensOn?.[0] !== 60) problems.push(`the set opened on ${JSON.stringify(report.opensOn)}, not its first scene`);

  // No plugin connected: a pad holds its scene over the built-in loop.
  await page.locator(".pad").first().click();
  await page.waitForTimeout(1500);
  await shot("02-audition");
  report.showingAfterClick = await page.locator(".layer-name .now").first().textContent();

  {
    const host = process.env.HOST ? spawn(process.env.HOST, ["30", "120", "256"], { stdio: "ignore" }) : process.env.DAW ? null : await playTracks(path.join(data, "hub.json"), 30);
    await page.waitForSelector(".link.on", { timeout: 8000 });
    report.connected = true;
    const seen = [], heard = new Set();
    for (let i = 0; i < 26; i += 1) {
      await page.waitForTimeout(500);
      const now = await page.locator(".layer-name .now").allTextContents();
      const key = `${await page.locator(".position").textContent()} ${now.join(" | ")}`;
      if (seen.at(-1)?.split(" ").slice(3).join(" ") !== now.join(" | ")) seen.push(key);
      heard.add(await page.locator(".transport .link").last().textContent());
      if (i === 8 || i === 13) await shot(i === 8 ? "03-live" : "03-live-3d");
      // The drum lights flash for about a tenth of a second: sample them fast for two seconds.
      if (i === 10) { report.drumLights = 0; for (let n = 0; n < 40; n += 1) { report.drumLights += await page.locator(".hit.on").count(); await page.waitForTimeout(50); } }
      if (i === 4) { await page.locator("nav button", { hasText: "Record" }).click(); report.recording = true; }
      if (i === 7) {
        await page.locator("nav button", { hasText: "Export" }).click();
        await page.waitForSelector(".sheet .choice");
        report.whileRecording = {
          disabled: await page.locator(".sheet .choice input").first().isDisabled(), chosen: await page.locator(".sheet .choice input:checked").count(),
          says: await page.locator(".sheet .choice code").first().textContent(), exports: await page.locator(".sheet button.primary").isEnabled(),
        };
        if (JSON.stringify(report.whileRecording) !== '{"disabled":true,"chosen":0,"says":"recording","exports":false}') problems.push(`the take being recorded was offered: ${JSON.stringify(report.whileRecording)}`);
        await page.locator(".sheet button", { hasText: "Cancel" }).click();
      }
      if (i === 20) await page.locator("nav button[aria-pressed=true]").first().click();
    }
    report.seen = seen;
    report.hears = [...heard];
    report.knobs = await page.locator(".knob code").allTextContents();
    host?.kill();
    await page.waitForTimeout(1500);
    report.takes = (await fs.readdir(path.join(home, "takes"))).sort();
    // The take carries the set as it was played, not just its file name.
    const header = JSON.parse((await fs.readFile(path.join(home, "takes", report.takes[0]), "utf8")).split("\n", 1)[0]);
    report.takeCarriesSet = { file: header.set.file, name: header.set.name, layers: header.set.layers.length, sound: header.sound?.rate ?? null };

    // Two replays of the take, 3D scenes and sound included, draw the same frames.
    report.replay = await app.evaluate(async ({ BrowserWindow }, query) => {
      const runs = [];
      for (let run = 0; run < 2; run += 1) {
        const window = new BrowserWindow({ width: 960, height: 540, useContentSize: true, show: false, webPreferences: { offscreen: true, backgroundThrottling: false } });
        window.webContents.setFrameRate(240);
        await window.loadURL(`stage://output/index.html?w=960&h=540&fx=1&${query}`);
        runs.push(await window.webContents.executeJavaScript(`(async () => {
          while (!window.report?.ready) await new Promise((resolve) => setTimeout(resolve, 50));
          const hashes = [];
          for (let n = 0; n <= 420; n += 1) { await stepTake(n, 60); if (n % 60 === 0) hashes.push((await hashFrame()).hash); }
          return { hashes, errors: [...report.faults, ...report.errors] };
        })()`));
        window.destroy();
      }
      return { same: JSON.stringify(runs[0].hashes) === JSON.stringify(runs[1].hashes), different: new Set(runs[0].hashes).size, errors: runs[0].errors };
    }, `take=${encodeURIComponent(`/home/takes/${report.takes[0]}`)}&set=${encodeURIComponent(`/home/sets/${header.set.file}`)}`);

    // Four older takes and one that cannot be read: all are listed, and any whole one can be reached and chosen.
    for (const name of ["old 1", "old 2", "old 3", "old 4", "torn"]) {
      const file = path.join(home, "takes", `${name}.take`);
      await fs.writeFile(file, name === "torn" ? '{"take":1,' : '{"take":1,"set":"night-drive.json","sound":null}\n');
      await fs.utimes(file, 1, name === "torn" ? 0 : 1);
    }
    await page.locator("nav button", { hasText: "Export" }).click();
    await page.waitForSelector(".sheet .choice");
    const oldest = page.locator(".sheet .choice", { hasText: "old 4" });
    await oldest.click();
    report.takesListed = {
      count: await page.locator(".sheet .choice").count(), chosen: await oldest.locator("input").isChecked(), unread: await page.locator(".sheet .unread").count(),
      scrolls: await page.locator(".takes").evaluate((list) => list.scrollHeight > list.clientHeight), sheetFits: await page.locator(".sheet").evaluate((sheet) => sheet.getBoundingClientRect().bottom <= innerHeight),
    };
    if (JSON.stringify(report.takesListed) !== '{"count":6,"chosen":true,"unread":1,"scrolls":true,"sheetFits":true}') problems.push(`the takes listed were ${JSON.stringify(report.takesListed)}`);
    await shot("04-export-takes");
    await page.locator(".sheet .choice").first().click();
    await shot("04-export");
    await page.locator(".sheet button.primary").click();
    await page.waitForSelector(".sheet button.primary:has-text('Show in Finder')", { timeout: 120000 });
    report.exported = await page.locator(".sheet .row code").textContent();
    report.exports = await fs.readdir(path.join(home, "exports"));
    // Keep the video and the take beside the screenshots; the home folder is thrown away.
    await fs.copyFile(path.join(home, "exports", report.exports[0]), path.join(out, "export.mp4"));
    for (const name of report.takes) await fs.copyFile(path.join(home, "takes", name), path.join(out, `take${path.extname(name)}`));
    await shot("05-exported");
    await page.locator(".sheet button", { hasText: "Done" }).click();
  }

  // A scene with a slip in its manifest is shown for what it is, among the others.
  await fs.writeFile(path.join(home, "library/scenes/zz-torn.html"), '<script type="application/json" id="scene">{"name":"X",}</script>');
  await page.reload();
  await page.waitForSelector(".pad img");
  await page.locator("nav button", { hasText: "Library" }).click();
  await page.waitForSelector(".tile img");
  await page.locator(".tile", { hasText: "Zz Torn" }).scrollIntoViewIfNeeded();
  await shot("06-library");
  report.tiles = await page.locator(".tile").count();
  report.unread = await page.locator(".tile:disabled").allInnerTexts();
  if (report.unread.length !== 1 || !/Can’t be read/.test(report.unread[0])) problems.push(`the scene that cannot be read showed as ${JSON.stringify(report.unread)}`);
  await page.locator("nav button", { hasText: "Library" }).click();
  // The picture is loaded afresh behind the Library: the pad still held plays again.
  await page.waitForTimeout(3000);
  report.afterLibrary = await showing();
  if (report.afterLibrary?.[0] !== 60) problems.push(`back from the Library the picture showed ${JSON.stringify(report.afterLibrary)}`);

  // Sign in with a key Anthropic refuses, then one it takes, and choose the other model and back.
  if (api && !real) {
    report.signIn = { before: await page.locator(".prompt input[aria-label]").first().getAttribute("placeholder") };
    await page.locator(".model > button").click();
    await shot("07-sign-in");
    await page.locator(".key input").fill("sk-ant-wrong");
    await page.locator(".key .primary").click();
    await page.waitForSelector(".model-sheet [role=alert]");
    report.signIn.refused = await page.locator(".model-sheet [role=alert]").textContent();
    await page.locator(".key input").fill("sk-ant-test");
    await page.keyboard.press("Enter");
    await page.waitForFunction(() => !document.querySelector(".key"));
    await page.locator(".model-sheet .segments button", { hasText: "Sonnet" }).click();
    await page.waitForFunction(() => document.querySelector(".model > button").textContent === "Sonnet 5.6");
    await shot("07-signed-in");
    report.signIn.after = await page.locator(".model-sheet p").first().textContent();
    report.signIn.keyOnDisk = (await fs.readFile(path.join(data, "anthropic.key"))).includes("sk-ant") ? "PLAIN" : "sealed";
    report.signIn.pageHoldsKey = await page.evaluate(() => document.documentElement.outerHTML.includes("sk-ant-test"));
    await page.keyboard.press("Escape");
  }
  if ((await page.locator(".pad.picked").count()) > 0) await page.locator(".pad.picked").first().click();   // unpick, so this is a new scene
  const before = await page.locator(".pad img").count();
  await page.locator(".prompt > input").fill("Slow concentric rings in deep red that pulse outward on every kick.");
  await page.keyboard.press("Enter");
  await page.waitForSelector(".making .working");
  await shot("07-making");
  await page.waitForSelector(".making .actions .primary", { timeout: 300000 });
  await page.waitForTimeout(1500);
  report.made = (await page.locator(".making").innerText()).split("\n").filter(Boolean);
  if (api) report.asked = api.requests.map(({ body }) => ({ model: body.model, messages: body.messages.length, lint: /"lint":\[[^\]]*\]/.exec(JSON.stringify(body.messages.at(-1)).replaceAll('\\"', '"'))?.[0] }));
  await shot("08-made");
  await page.locator(".making .actions .primary").click();
  await page.waitForTimeout(2000);
  report.padsAdded = (await page.locator(".pad img").count()) - before;
  // The agent's hidden check window is gone once the job is done.
  report.windowsAfterAgent = await app.evaluate(({ BrowserWindow }) => BrowserWindow.getAllWindows().length);
  await shot("09-kept");

  // Sets: make one, name it, fill a pad from the library, and switch back.
  await page.locator(".set > button").click();
  await page.locator(".menu button", { hasText: "New set" }).click();
  await page.waitForFunction(() => document.activeElement?.getAttribute("aria-label") === "Set name" && document.activeElement.value === "Untitled" && document.activeElement.selectionEnd === 8);
  await page.keyboard.type("Warehouse");
  await page.keyboard.press("Enter");
  await page.waitForTimeout(800);
  report.newSet = { name: await page.locator(".set input").inputValue(), pads: await page.locator(".pad img").count(), files: (await fs.readdir(path.join(home, "sets"))).sort() };
  await shot("10-new-set");
  await page.locator("button.pad.empty").nth(4).click();          // an empty pad of the second layer opens the library
  await page.locator(".tile").first().click();
  await page.waitForSelector(".pad img");
  report.newSet.afterAdding = await page.locator(".layer").nth(1).locator(".pad img").count();
  await page.locator(".set > button").click();
  await page.waitForSelector(".menu button");
  report.menu = await page.locator(".menu button").allTextContents();
  await shot("11-set-menu");
  await page.locator(".menu button", { hasText: "Night Drive" }).click();
  await page.waitForTimeout(800);
  report.backOnFirst = { name: await page.locator(".set input").inputValue(), pads: await page.locator(".pad img").count() };
  await page.locator(".set > button").click();
  await page.locator(".menu button", { hasText: "Warehouse" }).click();
  await page.waitForTimeout(500);
} catch (error) {
  report.failed = String(error);
  await shot("failed").catch(() => {});
}
report.problems = problems;
await app.close();

// The app comes back to the set that was open.
const again = await launch();
const reopened = await again.firstWindow();
await reopened.waitForSelector(".set input");
await reopened.waitForTimeout(800);
report.reopenedOn = { name: await reopened.locator(".set input").inputValue(), pads: await reopened.locator(".pad img").count() };
report.signedInStill = await reopened.locator(".model > button").textContent();
await again.close();
await api?.close();

console.log(JSON.stringify(report, null, 1));
for (const folder of [home, data]) if (folder) await fs.rm(folder, { recursive: true, force: true });
process.exit(report.failed || problems.length ? 1 : 0);
