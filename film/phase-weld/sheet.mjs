// node phase-weld/sheet.mjs <out dir> <second ...>: one bundle and one browser, many frames.
// ENTRY and FILM name another film: ENTRY=src/rack.tsx FILM=Backplane.
import { bundle } from "@remotion/bundler";
import {
  openBrowser,
  renderStill,
  selectComposition,
} from "@remotion/renderer";
import { mkdirSync } from "node:fs";
import { resolve } from "node:path";

const [out, ...times] = process.argv.slice(2);
mkdirSync(out, { recursive: true });
const serveUrl = await bundle({
  entryPoint: resolve(process.env.ENTRY ?? "src/weld.tsx"),
});
const chrome = {
  browserExecutable:
    "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome",
  chromeMode: "chrome-for-testing",
};
const browser = await openBrowser("chrome", chrome);
const composition = await selectComposition({
  serveUrl,
  id: process.env.FILM ?? "PhaseWeld",
  puppeteerInstance: browser,
  ...chrome,
});
const queue = [...times];
await Promise.all(
  Array.from({ length: 4 }, async () => {
    for (let t = queue.shift(); t !== undefined; t = queue.shift())
      await renderStill({
        composition,
        serveUrl,
        puppeteerInstance: browser,
        ...chrome,
        scale: 0.5,
        timeoutInMilliseconds: 60000,
        frame: Math.round(Number(t) * 30),
        output: `${out}/${String(Number(t).toFixed(1)).padStart(5, "0")}.png`,
      });
  }),
);
await browser.close({ silent: true });
process.exit(0);
