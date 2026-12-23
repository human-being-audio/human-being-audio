// A scene file as the output page gets it, and the modules it may import. Everything comes from this
// app's own folder: three.js, its addons, Stage's 3D helper and the encoder the export uses.
import path from "node:path";

const ROOT = path.join(import.meta.dirname, "..");
const THREE = path.join(ROOT, "node_modules/three");
const FILES = {
  "/vendor/mediabunny.min.mjs": path.join(ROOT, "node_modules/mediabunny/dist/bundles/mediabunny.min.mjs"),
  "/vendor/stage-3d.js": path.join(ROOT, "engine/stage-3d.js"),
  "/vendor/three/three.module.js": path.join(THREE, "build/three.module.js"),
  "/vendor/three/three.core.js": path.join(THREE, "build/three.core.js"),
};
const ADDONS = "/vendor/three/addons/";
const IMPORTS = { imports: { three: "/vendor/three/three.module.js", "three/addons/": ADDONS, "stage/3d": "/vendor/stage-3d.js" } };

// The file behind a /vendor/... address, or null for anything that is not one of the modules above.
export function vendorFile(pathname) {
  const address = decodeURIComponent(pathname);
  if (FILES[address]) return FILES[address];
  if (!address.startsWith(ADDONS) || !address.endsWith(".js")) return null;
  const folder = path.join(THREE, "examples/jsm");
  const target = path.normalize(path.join(folder, address.slice(ADDONS.length)));
  return target.startsWith(folder + path.sep) ? target : null;
}

// A scene may import only from /vendor/. It has no network and nothing external: it can only draw.
export const scenePolicy = (origin) => `default-src 'none'; script-src 'unsafe-inline' ${origin}/vendor/; style-src 'unsafe-inline'; img-src data: blob:; font-src data:; connect-src 'none'`;

// Runs before anything in the scene. It gathers what goes wrong from the first line on, so the agent
// hears of a script that never started, and seeds Math.random, which three.js and its addons call
// themselves: without that, two replays of one take could differ.
const PRELUDE = `(() => {
  const errors = (window.stageErrors = []);
  const add = (text) => { text = String(text).slice(0, 400); if (errors.length < 8 && !errors.includes(text)) errors.push(text); };
  addEventListener("error", (event) => add(event.message ?? "a script or module did not load"), true);
  addEventListener("unhandledrejection", (event) => add(event.reason));
  addEventListener("securitypolicyviolation", (event) => add("not allowed: " + event.effectiveDirective + " " + event.blockedURI));
  const log = console.error;
  console.error = (...parts) => { add(parts.join(" ")); log.apply(console, parts); };
  let state = 1;
  Math.random = () => { state = (state + 0x6d2b79f5) | 0; let t = Math.imul(state ^ (state >>> 15), 1 | state); t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t; return ((t ^ (t >>> 14)) >>> 0) / 4294967296; };
})()`.replace(/\n\s*/g, " ");
const HEAD = `<script>${PRELUDE}</script><script type="importmap">${JSON.stringify(IMPORTS)}</script>`;

// Added on the file's first line, so an error's line number is still the file's own.
export function scenePage(source) {
  const doctype = /^\s*<!doctype[^>]*>/i.exec(source)?.[0] ?? "";
  return doctype + HEAD + source.slice(doctype.length);
}
