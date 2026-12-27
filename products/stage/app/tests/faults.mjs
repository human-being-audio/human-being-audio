// Files that are missing or damaged, in the real output page: what stops an export, what never does, what a new Cut is
// blamed for, and that the live picture plays on. Runs inside Electron, with no window: npm run faults
import { app, BrowserWindow, session } from "electron";
import assert from "node:assert/strict";
import fs from "node:fs/promises";
import os from "node:os";
import path from "node:path";
import { openLibrary } from "../main/library.mjs";
import { createChecker, createCutChecker } from "../main/check.mjs";
import { exportTake } from "../main/export.mjs";
import { OUTPUT, registerOrigins, serveOrigins } from "../main/serve.mjs";

registerOrigins();
if (process.env.STAGE_SOFTWARE) for (const [name, value] of [["enable-unsafe-webgpu"], ["use-webgpu-adapter", "swiftshader"], ["use-angle", "swiftshader"]]) app.commandLine.appendSwitch(name, value);
const starter = path.join(import.meta.dirname, "../starter");
const CUTS = "/home/library/cuts/", LOOKS = "/home/library/looks/", SCENES = "/home/library/scenes/";
const BROKEN = "fn helper() -> f32 {\n  return 1.0;\n}\nfn NAME(uv: vec2f) -> vec4f {\n  return nothing_by_this_name(uv);\n}\n";

app.on("window-all-closed", () => {});
app.whenReady().then(async () => {
  let failed = 0;
  const home = await fs.mkdtemp(path.join(os.tmpdir(), "stage-faults-"));
  try {
    session.defaultSession.webRequest.onBeforeRequest((details, respond) => respond({ cancel: !/^(stage|data|blob|devtools):/.test(details.url) }));
    const library = await openLibrary(home, starter);
    let sent = 0;
    serveOrigins(library, async (_name, _position, request) => { sent += (await request.arrayBuffer()).byteLength; return true; });
    const scene = (name, colour, manifest = `{"name":"${name}"}`) => fs.writeFile(library.file("library/scenes", `${name}.html`), `<!doctype html><script type="application/json" id="scene">${manifest}</script><body style="background:${colour}">`);
    await scene("one", "#46c");
    await scene("two", "#c64");
    await scene("torn", "#fff", '{"name":"Torn",}');
    await fs.writeFile(library.file("library/looks", "broken.wgsl"), BROKEN.replace("NAME", "look"));
    await fs.writeFile(library.file("library/cuts", "broken.wgsl"), BROKEN.replace("NAME(uv: vec2f)", "cut(uv: vec2f, progress: f32)"));

    // Note 60 plays for two beats and 62 from the second: a cut between them, on a take of a second and a half.
    const lines = Array.from({ length: 31 }, (_, n) => {
      const us = 1e15 + n * 5e4, ppq = n * 0.1;
      const notes = { 0: [[1, 60, 1, 1, 0, us]], 10: [[1, 62, 1, 1, 1, us]], 20: [[0, 60, 1, 0, 2, us]] }[n] ?? [];
      const held = [...(n < 20 ? [[60, 1, 0]] : []), ...(n < 10 ? [] : [[62, 1, 1]])];
      return { id: "one", role: 1, us, ppq, bpm: 120, playing: true, sig: [4, 4], level: 0.1, knobs: Array(8).fill(0.5), notes, held };
    });
    await fs.writeFile(library.file("takes", "short.take"), [{ take: 1, set: null, sound: null }, ...lines].map((line) => `${JSON.stringify(line)}\n`).join(""));
    const setOf = (scenes, more = {}) => ({ name: "Set", cut: `${CUTS}push.wgsl`, look: null, layers: [{ name: "Back", cutBeats: 0.5, scenes: Object.fromEntries(Object.entries(scenes).map(([note, name]) => [note, `${SCENES}${name}.html`])) }], ...more });
    const save = async (set) => { await fs.writeFile(library.file(".drafts", "faults.json"), JSON.stringify(set)); return library.address(".drafts", "faults.json"); };
    const run = async (set, signal) => exportTake({ origin: OUTPUT, takeUrl: library.address("takes", "short.take"), setUrl: await save(set), look: Boolean(set.look), width: 320, height: 180, fps: 30, name: "x.mp4", signal });
    const plays = async (set) => assert.equal((await run(set)).frames, 45);
    const refuses = async (set, message) => {
      sent = 0;
      await assert.rejects(run(set), message);
      assert.equal(sent, 0, "part of a video was written");
    };
    const good = { 60: "one", 62: "two" };
    await fs.writeFile(library.file("library/scenes", "endless.html"), `<!doctype html><script type="application/json" id="scene">{"name":"Endless"}</script><body><script>addEventListener("frame", ({ detail }) => { while (detail.beat > 0.5); });</script>`);
    const later = (seconds, value) => new Promise((resolve) => setTimeout(resolve, seconds * 1000, value));
    const pages = () => app.getAppMetrics().filter(({ type }) => type === "Tab").length;
    // Stops work that a scene which never ends its frame has caught: it ends soon, with the reason, and leaves no window.
    const stops = async (work) => {
      const stop = new AbortController(), before = BrowserWindow.getAllWindows().length, running = pages();
      const over = work(stop.signal).then(() => "it finished", (error) => error);
      assert.equal(await Promise.race([over, later(3, "still going")]), "still going");
      stop.abort(new Error("Stopped."));
      assert.match(String(await Promise.race([over, later(5, "still going 5 s after")])), /Error: Stopped\./);
      assert.equal(BrowserWindow.getAllWindows().length, before, "its window is still open");
      for (let n = 0; pages() > running && n < 50; n += 1) await later(0.1);
      assert.ok(pages() <= running, "its scene still runs");
    };

    const checks = {
      "a take whose files are all there is exported": () => plays(setOf(good)),
      "a take is not exported without a scene it plays": () => refuses(setOf({ 60: "one", 62: "gone" }), /gone\.html did not load: the file is missing/),
      "a damaged scene the take plays is named too": () => refuses(setOf({ 60: "torn", 62: "two" }), /torn\.html did not load: .*JSON/),
      "a damaged scene and a missing one that it never plays do not stop it": () => plays(setOf({ ...good, 64: "torn", 65: "gone" })),
      "a Look that is gone or broken stops it": async () => {
        await refuses(setOf(good, { look: `${LOOKS}gone.wgsl` }), /gone\.wgsl did not load: the file is missing/);
        await refuses(setOf(good, { look: `${LOOKS}broken.wgsl` }), /broken\.wgsl did not load: line 5: .*nothing_by_this_name/);
      },
      "a Cut that is gone or broken stops a take that cuts, and no other": async () => {
        await refuses(setOf(good, { cut: `${CUTS}gone.wgsl` }), /gone\.wgsl did not load: the file is missing/);
        await refuses(setOf(good, { cut: `${CUTS}broken.wgsl` }), /broken\.wgsl did not load: line 5: .*nothing_by_this_name/);
        await plays(setOf({ 60: "one" }, { cut: `${CUTS}gone.wgsl` }));
      },
      "an export stuck in a scene that never ends its frame can be stopped": () => stops((signal) => run(setOf({ 60: "endless", 62: "endless" }), signal)),
      "a check stuck in such a scene can be stopped, of a scene or of a Cut": async () => {
        const set = setOf({ 60: "endless", 62: "endless" });
        Object.assign(set.layers[0], { cutBeats: 2, clip: [[60, 0, 6], [62, 4, 12]] });
        const url = await save(set);
        for (const [file, open] of [["library/scenes/endless.html", () => createChecker(OUTPUT)], ["library/cuts/push.wgsl", () => createCutChecker(OUTPUT, url)]]) {
          const check = open(), source = await fs.readFile(library.file(file), "utf8");
          await stops((signal) => check(library.address(...file.split("/")), source, signal).finally(check.dispose));
        }
      },
      "a take played with the DAW stopped cuts, and is the same picture each time": async () => {
        // The transport stands at beat 8 throughout: 60 from the start, 62 at half a second, 60 let go soon after.
        const still = Array.from({ length: 31 }, (_, n) => {
          const us = 1e15 + n * 5e4;
          const notes = { 0: [[1, 60, 1, 1, 8, us]], 10: [[1, 62, 1, 1, 8, us]], 12: [[0, 60, 1, 0, 8, us]] }[n] ?? [];
          const held = [...(n < 12 ? [[60, 1, 8]] : []), ...(n < 10 ? [] : [[62, 1, 8]])];
          return { id: "one", role: 1, us, ppq: 8, bpm: 120, playing: false, sig: [4, 4], level: 0.1, knobs: Array(8).fill(0.5), notes, held };
        });
        await fs.writeFile(library.file("takes", "still.take"), [{ take: 1, set: null, sound: null }, ...still].map((line) => `${JSON.stringify(line)}\n`).join(""));
        const set = await save(setOf(good));
        const run = async () => {   // a page of its own, as an export has: the picture feeds on the frame before
          const window = new BrowserWindow({ width: 320, height: 180, show: false, webPreferences: { offscreen: true, backgroundThrottling: false } });
          const page = (code) => window.webContents.executeJavaScript(code);
          await window.loadURL(`${OUTPUT}/index.html?w=320&h=180&take=${encodeURIComponent(library.address("takes", "still.take"))}&set=${encodeURIComponent(set)}`);
          await page("new Promise((resolve, reject) => (function poll(n) { window.report?.ready ? resolve() : n > 400 ? reject(new Error('it did not start')) : setTimeout(() => poll(n + 1), 50); })(0))");
          const seen = await page(`(async () => { const seen = []; for (let n = 0; n < 45; n += 1) { await stepTake(n, 30); const { layers: [layer] } = layersAt(); seen.push({ ...layer, hash: (await hashFrame()).hash }); } return seen; })()`);
          window.destroy();
          return seen;
        };
        const [first, second] = [await run(), await run()];
        assert.deepEqual(first, second);
        const cutting = first.filter(({ from }) => from === 60);
        assert.ok(cutting.length >= 7 && cutting.at(-1).progress > 0.8, `the cut went ${cutting.map(({ progress }) => progress).join(", ")}`);
        assert.ok(new Set(cutting.map(({ hash }) => hash)).size > 5, "the picture stood still during the cut");
        assert.deepEqual([first.at(-1).from, first.at(-1).to], [null, 62]);
      },
      "live, a set with a broken Look, Cut and scene still plays, and each is named": async () => {
        const window = new BrowserWindow({ width: 320, height: 180, show: false, webPreferences: { offscreen: true, backgroundThrottling: false } });
        const set = setOf({ 60: "one", 62: "torn" }, { look: `${LOOKS}broken.wgsl`, cut: `${CUTS}broken.wgsl` });
        set.layers[0].clip = [[60, 0, 100]];
        await window.loadURL(`${OUTPUT}/index.html?w=320&h=180&set=${encodeURIComponent(await save(set))}`);
        const page = (code) => window.webContents.executeJavaScript(code);
        await page("new Promise((resolve, reject) => (function poll(n) { window.report?.ready ? resolve() : n > 400 ? reject(new Error('it did not start')) : setTimeout(() => poll(n + 1), 50); })(0))");
        for (let n = 0; n < 5; n += 1) await page(`stepTo(${n}, 60, 120)`);
        const { lit, said, errors } = await page("hashFrame().then(({ litFraction }) => ({ lit: litFraction, said: report.faults.map(({ message }) => message), errors: report.errors }))");
        window.destroy();
        assert.ok(lit > 0.3, `${lit} of the picture is lit`);
        assert.deepEqual(errors, []);
        assert.deepEqual(said.map((message) => message.split(" ")[0]).sort(), ["broken.wgsl", "broken.wgsl", "torn.html"]);
      },
      "a good Cut passes in a set whose other files are damaged, and a broken one is told why": async () => {
        const set = setOf({ 60: "one", 62: "two", 64: "torn", 65: "gone" }, { cut: null, look: `${LOOKS}gone.wgsl` });
        Object.assign(set.layers[0], { cutBeats: 2, clip: [[60, 0, 6], [62, 4, 12]] });
        const check = createCutChecker(OUTPUT, await save(set));
        const tried = async (name) => (await check(`${CUTS}${name}`, await fs.readFile(library.file("library/cuts", name), "utf8"))).report;
        const [push, broken, again] = [await tried("push.wgsl"), await tried("broken.wgsl"), await tried("push.wgsl")];
        check.dispose();
        for (const report of [push, again]) assert.deepEqual([report.passed, report.errors], [true, []], JSON.stringify(report));
        assert.equal(broken.passed, false);
        assert.equal(broken.errors.length, 1, JSON.stringify(broken.errors));
        assert.match(broken.errors[0], /^broken\.wgsl did not load: line 5: /);
      },
    };
    for (const [name, body] of Object.entries(checks)) {
      const started = Date.now();
      try { await body(); console.log(`ok   ${name} (${((Date.now() - started) / 1000).toFixed(1)} s)`); } catch (error) { failed += 1; console.log(`FAIL ${name}\n     ${String(error.message).split("\n").join("\n     ")}`); }
    }
  } catch (error) {
    failed += 1;
    console.log(`FAIL ${error.stack}`);
  }
  await fs.rm(home, { recursive: true, force: true });
  app.exit(failed ? 1 : 0);
});
