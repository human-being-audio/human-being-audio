// The app's own checker over every starter scene, then the 3D ones through the compositor: is a WebGL
// canvas really in the picture, and are two replays the same? Runs inside Electron, with no window:
//   npm run scenes            all of them
//   npm run scenes -- 3d      those whose name holds "3d"
//   npm run scenes -- --pictures   also saves each scene's library picture beside it
import { app, BrowserWindow, session } from "electron";
import fs from "node:fs/promises";
import os from "node:os";
import path from "node:path";
import { openLibrary } from "../main/library.mjs";
import { createChecker } from "../main/check.mjs";
import { OUTPUT, registerOrigins, serveOrigins } from "../main/serve.mjs";

registerOrigins();
const args = process.argv.slice(2).filter((arg) => !arg.endsWith("scenes.mjs"));
const only = args.find((arg) => !arg.startsWith("--")) ?? "";
const starter = path.join(import.meta.dirname, "../starter"), out = path.join(import.meta.dirname, "../out");

app.on("window-all-closed", () => {});
app.whenReady().then(async () => {
  let failed = 0;
  const home = await fs.mkdtemp(path.join(os.tmpdir(), "stage-scenes-"));
  try {
    session.defaultSession.webRequest.onBeforeRequest((details, respond) => respond({ cancel: !/^(stage|data|blob|devtools):/.test(details.url) }));
    const library = await openLibrary(home, starter);
    serveOrigins(library);
    await fs.mkdir(out, { recursive: true });
    const check = createChecker(OUTPUT);
    // The skill document's own examples are scenes too, and the model learns from them.
    const examples = [...(await fs.readFile(path.join(import.meta.dirname, "../skill/SCENE.md"), "utf8")).matchAll(/```html\n(<!doctype html>[\s\S]*?)```/g)];
    for (const [i, [, source]] of examples.entries()) await fs.writeFile(library.file("library", "scenes", `skill-example-${i + 1}${source.includes("stage/3d") ? "-3d" : ""}.html`), source);
    for (const scene of (await library.list()).scenes.filter((item) => item.url.includes(only))) {
      const { report, pictures } = await check(scene.url, await fs.readFile(library.resolve(scene.url), "utf8"));
      failed += Number(!report.passed);
      const name = path.basename(scene.url, ".html");
      console.log(`${report.passed ? "pass" : "FAIL"}  ${name}  ${JSON.stringify(report)}`);
      for (const [i, picture] of pictures.entries()) await fs.writeFile(path.join(out, `scene-${name}-${i}.jpg`), Buffer.from(picture, "base64"));
      if (args.includes("--pictures") && pictures[0] && !name.startsWith("skill-")) await fs.writeFile(path.join(starter, "library/scenes", `${name}.jpg`), Buffer.from(pictures[0], "base64"));
      if (!name.includes("3d")) continue;
      const replay = async (keep) => {
        const window = new BrowserWindow({ width: 960, height: 540, useContentSize: true, show: false, webPreferences: { offscreen: true, backgroundThrottling: false } });
        window.webContents.setFrameRate(240);
        const page = (code) => window.webContents.executeJavaScript(code);
        await window.loadURL(`${OUTPUT}/index.html?w=960&h=540&fx=0&layers=${encodeURIComponent(scene.url)}`);
        await page(`new Promise((resolve) => (function poll(n) { window.report?.ready || n > 200 ? resolve() : setTimeout(() => poll(n + 1), 50); })(0))`);
        const frames = [];
        for (let n = 0; n <= 90; n += 1) { await page(`stepTo(${n}, 60, 120)`); if (n % 15 === 0) frames.push(await page("hashFrame()")); }
        if (keep) await fs.writeFile(path.join(out, `composited-${name}.png`), (await window.webContents.capturePage()).toPNG());
        const errors = await page("[...report.errors, ...report.faults.map((fault) => fault.message), ...report.layers.flatMap((layer) => layer.errors)]");
        window.destroy();
        return { frames, errors };
      };
      const first = await replay(true), second = await replay(false);
      const lit = Math.min(...first.frames.map((frame) => frame.litFraction)), moves = new Set(first.frames.map((frame) => frame.hash)).size;
      const same = JSON.stringify(first.frames) === JSON.stringify(second.frames);
      const good = lit > 0.02 && moves === first.frames.length && same && !first.errors.length;
      failed += Number(!good);
      console.log(`${good ? "pass" : "FAIL"}  ${name} composited  ${JSON.stringify({ lit, moves, of: first.frames.length, same, errors: first.errors })}`);
    }
    check.dispose();
  } catch (error) {
    failed += 1;
    console.log(`FAIL  ${error.stack}`);
  }
  await fs.rm(home, { recursive: true, force: true });
  app.exit(failed ? 1 : 0);
});
