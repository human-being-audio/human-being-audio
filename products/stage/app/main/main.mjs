// Stage, the app. One window. This process owns everything with a privilege: the hub the plugins
// connect to, the files on disk, the agent and its key, recording and export.
//
// Two origins keep those privileges away from scene files, which other people or a model wrote:
//   stage://app/      the app's own page. It alone gets the bridge in preload.cjs.
//   stage://output/   the picture: the engine page and, under /home/, the person's files. It runs
//                     in a frame inside the app's page, and has no bridge at all.
//
// A scene shares the output origin with the engine page, so it can use that page's fetch and read
// the person's files. What it must not do is send them anywhere. So no page in this app can reach
// the network at all: every request that is not stage:// is cancelled, no frame may navigate away
// or open a window, and the window itself only ever shows the app's page. The only thing that talks
// to the network is the agent, from this process.
import { app, BrowserWindow, ipcMain, powerMonitor, safeStorage, session, shell } from "electron";
import fs from "node:fs/promises";
import path from "node:path";
import { startHub } from "./hub.mjs";
import { freePads } from "./pads.mjs";
import { openLibrary } from "./library.mjs";
import { createChecker, createCutChecker } from "./check.mjs";
import { openClaude } from "./claude.mjs";
import { explain, writeFile, SCENE_JOB, CUT_JOB } from "./agent.mjs";
import { openJobs, takeTurns } from "./job.mjs";
import { exportTake } from "./export.mjs";
import { openVideo } from "./files.mjs";
import { OUTPUT, registerOrigins, serveOrigins } from "./serve.mjs";
import { APP_PAGE, fromAppPage, isAppPage } from "./app-page.mjs";

const ROOT = path.join(import.meta.dirname, "..");
// In development the app's own page comes from Vite on localhost. Nothing else is ever allowed.
const DEV = process.env.STAGE_DEV_URL ? new URL(process.env.STAGE_DEV_URL) : null;
const allowed = (address) => {
  const url = new URL(address);
  return ["stage:", "data:", "blob:", "devtools:", "about:"].includes(url.protocol) || (DEV !== null && url.host === DEV.host);
};

// The plug-in's own standalone app is Stage; this is the screen it plays on. The plug-ins look for the
// hub file under this name.
app.setName("Stage Screen");
// Tests keep the app's own data (the hub file, the key, the settings) away from the person's.
if (process.env.STAGE_DATA) app.setPath("userData", process.env.STAGE_DATA);
// One Stage Screen for each data folder: the plug-ins find it through the one hub file there.
const first = app.requestSingleInstanceLock();
if (!first) app.quit();
registerOrigins();
// A name to look up leaves the computer before any request is made, so the filter below never sees it: a scene could
// spell a file out in names. Chromium looks up none. The agent's requests are Node's, which does its own.
app.commandLine.appendSwitch("host-resolver-rules", `MAP * ~NOTFOUND${DEV ? `, EXCLUDE ${DEV.hostname}` : ""}`);

app.on("web-contents-created", (_event, contents) => {
  contents.setWindowOpenHandler(() => ({ action: "deny" }));
  // WebRTC is not an ordinary request, so the filter never sees it. This makes it use the proxy
  // set below, which goes nowhere.
  contents.setWebRTCIPHandlingPolicy("disable_non_proxied_udp");
  // The preload goes to whatever page is on top, so no page may put another one there. The hidden
  // windows' pages are loaded from this process, which this event does not cover.
  contents.on("will-frame-navigate", (event) => (event.isMainFrame ? isAppPage(event.url) : allowed(event.url)) || event.preventDefault());
});

app.whenReady().then(async () => {
  if (!first) return;
  session.defaultSession.webRequest.onBeforeRequest((details, respond) => respond({ cancel: !allowed(details.url) }));
  // A proxy that is not there: anything that slips past the filter has nowhere to go. stage:// is
  // served by this process and never touches it. Chromium leaves localhost unproxied, which is
  // what development needs.
  await session.defaultSession.setProxy({ proxyRules: "127.0.0.1:9" });
  // Electron grants what a page asks for unless it is told not to. Nothing in Stage asks for anything.
  session.defaultSession.setPermissionRequestHandler((_contents, _permission, respond) => respond(false));
  session.defaultSession.setPermissionCheckHandler(() => false);
  const library = await openLibrary(process.env.STAGE_HOME ?? path.join(app.getPath("music"), "Stage"), path.join(ROOT, "starter"));
  let { file: setFile, set } = await library.lastSet();
  const inTurn = takeTurns();   // or a set slow to read opens over the one asked for after it
  const open = (name) => inTurn(async () => {
    if (!(await library.sets()).includes(name)) throw new Error("no such set");
    set = await library.readSet(name);
    setFile = name;
    await library.rememberSet(name);
    return { file: setFile, ...set };
  });
  let expectedUpload = null;   // the one file an export in progress may write: { name, video }
  const videoDraft = library.file(".drafts", "export.mp4");
  await fs.rm(videoDraft, { force: true });   // from an export that was quit

  serveOrigins(library, async (name, position, request) => {
    const expected = expectedUpload;
    if (!expected || name !== expected.name || !Number.isSafeInteger(position) || position < 0) return false;
    await expected.video.write(position, Buffer.from(await request.arrayBuffer()));
    return true;
  });
  const claude = openClaude(app.getPath("userData"), safeStorage);
  const jobs = openJobs(), exports = openJobs();

  const window = new BrowserWindow({
    width: 1440, height: 900, minWidth: 1180, minHeight: 760, backgroundColor: "#0f0e14", titleBarStyle: "hiddenInset", show: process.env.STAGE_HIDDEN !== "1",
    // The Stage usually sits behind a DAW. It must keep its frame rate there.
    webPreferences: { preload: path.join(import.meta.dirname, "preload.cjs"), backgroundThrottling: false },
  });
  const hub = await startHub(path.join(app.getPath("userData"), "hub.json"), (line) => window.isDestroyed() || window.webContents.send("line", line),
    (why) => window.isDestroyed() || window.webContents.send("take:ended", why));
  powerMonitor.on("resume", () => window.isDestroyed() || window.webContents.send("wake"));
  const checkScene = createChecker(OUTPUT);

  const saidWhy = (error) => ({ error: String(error.message ?? error) });
  const handlers = {
    "set:get": () => ({ file: setFile, ...set }),
    "set:list": () => library.listSets(),
    "set:open": ({ file }) => open(file),
    "set:new": async () => open(await library.createSet()),
    async "set:rename"({ name }) {
      set.name = name.trim() || "Untitled";
      await library.writeSet(setFile, set);
      return { file: setFile, ...set };
    },
    "library:list": () => library.list(),
    async "set:assign"({ layer, note, url }) {
      const scenes = set.layers[layer].scenes;
      const target = note ?? freePads(scenes)[0];
      // Older sets can have pads above G8. Their scenes can still be edited.
      if (!Number.isInteger(target) || (target < 0 || target > 127) && !Object.hasOwn(scenes, target)) return { file: setFile, ...set };
      scenes[target] = url;
      await library.writeSet(setFile, set);
      return { file: setFile, ...set };
    },
    async "set:choose"({ cut, look }) {
      if (cut !== undefined) set.cut = cut;
      if (look !== undefined) set.look = look;
      await library.writeSet(setFile, set);
      return { file: setFile, ...set };
    },
    // The agent. What is selected decides what it writes: nothing, a new scene; one scene, a
    // change to it; two scenes, a Cut between them.
    "agent:make": ({ request, change, pair }, sender) => jobs.start(async (signal) => {
      if (!(await claude.state()).source) return { error: "Stage needs a sign-in before it can make things. Open the model menu beside the prompt." };
      const kind = pair ? "cuts" : "scenes";
      const stem = `${request.toLowerCase().replace(/[^a-z0-9]+/g, "-").replace(/^-|-$/g, "").slice(0, 28)}-${Date.now().toString(36).slice(-4)}`;
      const file = library.file("library", kind, stem + library.kinds[kind]);
      const url = library.address("library", kind, stem + library.kinds[kind]);
      let check = checkScene;
      if (pair) {
        // The Cut is played between the two scenes selected, on a set made for the purpose.
        await fs.writeFile(library.file(".drafts", "pair.json"), JSON.stringify({ cutBeats: 2, scenes: { 60: pair[0], 62: pair[1] }, clip: [[60, 0, 6], [62, 4, 12]] }));
        check = createCutChecker(OUTPUT, library.address(".drafts", "pair.json"));
      }
      try {
        signal.throwIfAborted();
        const result = await writeFile({
          client: await claude.client(), model: await claude.model(), request, file, url, check, signal, field: pair ? "wgsl" : "html",
          instructions: (await fs.readFile(path.join(ROOT, "skill", pair ? "CUT.md" : "SCENE.md"), "utf8")) + (pair ? CUT_JOB : SCENE_JOB),
          existing: change && (await fs.readFile(library.resolve(change), "utf8")),
          onEvent: (event) => signal.aborted || sender.isDestroyed() || sender.send("agent:event", event),
        });
        // Nothing was ever saved, so there is nothing to keep: say why.
        if (!result.attempts.length) return { error: result.note ?? "Claude replied without making anything." };
        const picture = result.pictures[pair ? 2 : 0];
        if (picture) await fs.writeFile(file.replace(/\.\w+$/, ".jpg"), Buffer.from(picture, "base64"));
        return { url, kind, passed: result.passed, said: result.said, note: result.note, seconds: result.seconds, saves: result.attempts.length, checks: result.checks };
      } catch (error) {
        await fs.rm(file, { force: true });
        return { error: explain(error, signal.aborted) };
      } finally {
        check.dispose();   // its hidden window; the next job opens a fresh one
      }
    }) ?? { error: "Stage is already making something." },
    "agent:stop": () => jobs.stop(),
    // Which model writes, and the sign-in. No answer ever holds the key itself.
    "claude:get": () => claude.state(),
    "claude:model": ({ id }) => claude.choose(id),
    "claude:key": ({ key }) => claude.saveKey(key),
    "claude:forget": () => claude.forgetKey(),
    async "agent:discard"({ url }) {
      const file = library.resolve(url);
      if (file) await Promise.all([fs.rm(file, { force: true }), fs.rm(file.replace(/\.\w+$/, ".jpg"), { force: true })]);
    },
    // A take is named for when it started. Its header carries the set as it was at that moment, so
    // a later change to the set does not change what the take exports.
    async "take:record"({ soundId }) {
      const stamp = new Date();
      const pad = (value) => String(value).padStart(2, "0");
      const name = `${stamp.getFullYear()}-${pad(stamp.getMonth() + 1)}-${pad(stamp.getDate())} ${pad(stamp.getHours())}.${pad(stamp.getMinutes())}.${pad(stamp.getSeconds())}`;
      return hub.record(library.file("takes"), name, soundId, { set: { file: setFile, ...set } }).then((recorded) => ({ name: recorded }), saidWhy);
    },
    "take:finish": () => hub.finish().catch(saidWhy),
    "take:recording": () => hub.began,
    "take:list": () => library.takes(hub.recording),
    "take:export": ({ take, height, fps }) => exports.start(async (signal) => {
      if (take === hub.recording) throw new Error("the take is still being recorded");
      const header = await library.takeHeader(take);
      // Takes made before the set was stored in the header only name its file.
      const played = header.set && typeof header.set === "object" ? header.set : await library.readSet(header.set ?? setFile);
      await fs.writeFile(library.file(".drafts", "take-set.json"), JSON.stringify(played));
      const name = `${take} ${height}p${fps}.mp4`;
      const video = await openVideo(videoDraft, library.file("exports", name));
      expectedUpload = { name, video };
      try {
        const result = await exportTake({
          origin: OUTPUT, name, fps, height, signal, width: Math.round((height * 16) / 9), look: Boolean(played.look),
          takeUrl: library.address("takes", `${take}.take`), setUrl: library.address(".drafts", "take-set.json"),
        });
        expectedUpload = null;
        await video.keep();
        return { file: library.file("exports", name), ...result };
      } catch (error) {
        expectedUpload = null;
        await video.drop();
        throw signal.aborted ? new Error("Stopped.") : error;
      }
    })?.catch(saidWhy) ?? { error: "Stage is already exporting a take." },
    "take:stop": () => exports.stop(),
    reveal: ({ file }) => shell.showItemInFolder(file),
  };
  for (const [channel, handler] of Object.entries(handlers)) {
    ipcMain.handle(channel, (event, payload) => {
      if (!fromAppPage(event, window)) throw new Error("only the app's own page may call this");
      return handler(payload ?? {}, event.sender);
    });
  }

  // A page loaded again has forgotten what it asked for: nobody would hear how it went, and nobody could stop it.
  window.webContents.on("did-navigate", () => { jobs.stop(); exports.stop(); });
  // One window: when it closes the app is done, whatever hidden windows a job may still hold.
  window.on("closed", () => app.quit());
  app.on("second-instance", () => {
    if (window.isDestroyed()) return;   // quitting, with a take to finish
    if (window.isMinimized()) window.restore();
    window.show();
  });
  // Electron does not wait for a handler, and a take being recorded still has to be finished.
  let stopping = null, stopped = false;
  app.on("will-quit", (event) => {
    if (stopped) return;
    event.preventDefault();
    stopping ??= hub.stop().catch((error) => console.error(error)).then(() => { stopped = true; app.quit(); });
  });
  await window.loadURL(APP_PAGE);
});
