// Render transparent 1920x1080 caption overlays in the website's own fonts (Anybody, Martian Mono) with
// Playwright from web/node_modules. Three card types: "title" (small card, bottom-left, over the first wide
// shot), "lower" (lower-third over a close shot), "end" (full-screen dimmed end card). A title or lower card's
// "width" (max px) and "bottom" (px) move its edges off a label it would cut, or fit a long product name.
// Usage: node captions.mjs <captions.json> <out dir>       (see examples/*/captions.json)
import { execSync } from "node:child_process";
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const repo = execSync("git rev-parse --show-toplevel", { cwd: here }).toString().trim();
const { chromium } = await import(pathToFileURL(join(repo, "web/node_modules/@playwright/test/index.mjs")).href);
const NM = join(repo, "web/node_modules/@fontsource-variable");
const [specPath, outDir] = process.argv.slice(2);
const spec = JSON.parse(readFileSync(specPath, "utf8"));
mkdirSync(outDir, { recursive: true });

const css = `
@font-face{font-family:Anybody;src:url(file://${NM}/anybody/files/anybody-latin-standard-normal.woff2) format("woff2");font-weight:100 900;font-stretch:50% 150%}
@font-face{font-family:"Martian Mono";src:url(file://${NM}/martian-mono/files/martian-mono-latin-standard-normal.woff2) format("woff2");font-weight:100 800;font-stretch:75% 112.5%}
*{box-sizing:border-box;margin:0}
html,body{width:1920px;height:1080px;background:transparent;-webkit-font-smoothing:antialiased;color:#eef0f6;font-family:Anybody,sans-serif}
.lower{position:absolute;left:64px;bottom:64px;max-width:700px;padding:26px 34px 28px 34px;border-radius:14px;
  background:rgba(10,11,18,var(--a,.84));border:1px solid rgba(238,240,246,.13);box-shadow:0 18px 60px rgba(0,0,0,.45)}
.lower::before{content:"";position:absolute;left:0;top:22px;bottom:22px;width:5px;border-radius:0 4px 4px 0;background:var(--c)}
.kicker{font-family:"Martian Mono",monospace;font-stretch:87.5%;font-weight:500;font-size:19px;letter-spacing:.06em;text-transform:uppercase;color:var(--c)}
.title{font-size:58px;font-weight:760;font-stretch:124%;letter-spacing:-.02em;line-height:1.02;margin:10px 0 10px}
.desc{font-size:25px;font-weight:430;line-height:1.35;color:#c4c8d6}
.card{position:absolute;inset:0;display:flex;flex-direction:column;justify-content:center;padding:0 150px;
  background:radial-gradient(120% 90% at 30% 50%,rgba(8,9,15,.80),rgba(8,9,15,.94))}
.word{font-size:150px;font-weight:800;font-stretch:138%;letter-spacing:-.035em;line-height:.95}
.word b{color:var(--c);font-weight:800}
.sub{font-size:38px;font-weight:460;color:#d3d6e2;margin-top:26px;font-stretch:104%}
.meta{font-family:"Martian Mono",monospace;font-stretch:87.5%;font-weight:500;font-size:22px;letter-spacing:.07em;text-transform:uppercase;color:#9aa0b4;margin-top:34px}
.url{font-size:44px;font-weight:700;font-stretch:118%;color:var(--c);margin-top:40px}
.title-card{position:absolute;left:64px;bottom:64px;max-width:720px;padding:34px 40px;border-radius:18px;background:rgba(10,11,18,.80);border:1px solid rgba(238,240,246,.12);box-shadow:0 24px 80px rgba(0,0,0,.5)}
.title-card .word{font-size:84px;margin-top:14px}
.title-card .sub{font-size:27px;margin-top:14px}
`;
const esc = (s = "") => String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;");
const word = ([plain, accent]) => `<div class="word">${esc(plain)}<b>${esc(accent)}</b></div>`;
const render = (c) => {
  const col = c.color || spec.accent;
  if (c.type === "title")
    return `<div class="title-card" style="--c:${col}${c.width ? `;max-width:${c.width}px` : ""}${c.bottom ? `;bottom:${c.bottom}px` : ""}"><div class="kicker">${esc(c.kicker || "Human Being Audio")}</div>${word(c.word)}<div class="sub">${esc(c.sub)}</div></div>`;
  if (c.type === "end")
    return `<div class="card" style="--c:${col}"><div class="kicker">${esc(c.kicker || "Human Being Audio")}</div><div style="margin-top:18px">${word(c.word)}</div><div class="sub">${esc(c.sub)}</div><div class="meta">${esc(c.meta || "VST3 · CLAP · Audio Unit · Standalone — macOS · Windows · Ubuntu")}</div><div class="url">${esc(c.url || "humanbeingaudio.com")}</div></div>`;
  return `<div class="lower" style="--c:${col}${c.width ? `;max-width:${c.width}px` : ""}${c.bottom ? `;bottom:${c.bottom}px` : ""}${c.alpha ? `;--a:${c.alpha}` : ""}"><div class="kicker">${esc(c.kicker)}</div><div class="title">${esc(c.title)}</div><div class="desc">${esc(c.desc)}</div></div>`;
};

const browser = await chromium.launch();
const page = await browser.newPage({ viewport: { width: 1920, height: 1080 }, deviceScaleFactor: 1 });
for (const [name, c] of Object.entries(spec.caps)) {
  const html = resolve(outDir, `_${name}.html`);
  writeFileSync(html, `<!doctype html><html><head><meta charset="utf-8"><style>${css}</style></head><body>${render(c)}</body></html>`);
  await page.goto(pathToFileURL(html).href);
  await page.evaluate(() => document.fonts.ready);
  const ok = await page.evaluate(() => document.fonts.check("700 20px Anybody") && document.fonts.check("500 20px 'Martian Mono'"));
  if (!ok) throw new Error(`fonts did not load for ${name} (run npm ci in web/)`);
  await page.screenshot({ path: resolve(outDir, `${name}.png`), omitBackground: true });
  console.log("wrote", name);
}
await browser.close();
