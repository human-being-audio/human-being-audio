// The two origins, answered by this process. stage://app/ is the app's own page. stage://output/ is
// the picture: the engine, the modules scenes may import and, under /home/, the person's files.
import { protocol } from "electron";
import fs from "node:fs/promises";
import path from "node:path";
import { fileResponse } from "./files.mjs";
import { scenePage, scenePolicy, vendorFile } from "./scene-page.mjs";

const ROOT = path.join(import.meta.dirname, "..");
export const OUTPUT = "stage://output";
const TYPES = {
  ".html": "text/html; charset=utf-8", ".js": "text/javascript", ".mjs": "text/javascript", ".css": "text/css", ".json": "application/json",
  ".wgsl": "text/plain", ".jpg": "image/jpeg", ".png": "image/png", ".svg": "image/svg+xml", ".wav": "audio/wav", ".take": "text/plain", ".woff2": "font/woff2",
};
// The engine pages get a policy too. The app's request filter is what stops the network; this is a
// second lock on the same door.
const ENGINE_POLICY = "default-src 'self' data: blob: 'unsafe-inline' 'wasm-unsafe-eval'; connect-src 'self' data: blob:";

// Before the app is ready.
export const registerOrigins = () => protocol.registerSchemesAsPrivileged([{ scheme: "stage", privileges: { standard: true, secure: true, supportFetchAPI: true, stream: true } }]);

const headersFor = (file, more) => ({ "Content-Type": TYPES[path.extname(file ?? "")] ?? "application/octet-stream", "Cache-Control": "no-store", ...more });
async function sendScene(file) {
  const source = file && (await fs.readFile(file, "utf8").catch(() => null));
  if (source === null) return new Response("Not found", { status: 404 });
  return new Response(scenePage(source), { headers: headersFor(file, { "Content-Security-Policy": scenePolicy(OUTPUT) }) });
}
// `upload` takes a piece of the one file an export in progress may write.
async function receive(upload, url, request) {
  try {
    const taken = await upload(url.searchParams.get("name"), Number(url.searchParams.get("position") ?? NaN), request);
    return new Response(null, { status: taken ? 204 : 403 });
  } catch (error) {
    return new Response(String(error.message ?? error), { status: 500 });
  }
}

export function serveOrigins(library, upload = async () => false) {
  protocol.handle("stage", async (request) => {
    const url = new URL(request.url);
    const send = (file, headers) => fileResponse(file, request.headers.get("range"), headersFor(file, headers));
    if (url.host === "app") return send(path.join(ROOT, "dist", url.pathname === "/" ? "index.html" : path.normalize(url.pathname)));
    if (url.host !== "output") return new Response("Not found", { status: 404 });
    if (request.method === "POST" && url.pathname === "/upload") return receive(upload, url, request);
    if (url.pathname.startsWith("/vendor/")) return send(vendorFile(url.pathname));
    if (url.pathname.startsWith("/home/")) return (url.pathname.endsWith(".html") ? sendScene : send)(library.resolve(url.pathname));
    return send(path.join(ROOT, "engine", path.normalize(url.pathname)), url.pathname.endsWith(".html") ? { "Content-Security-Policy": ENGINE_POLICY } : {});
  });
}
