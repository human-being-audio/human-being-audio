// The two origins, answered by this process. stage://app/ is the app's own page. stage://output/ is
// the picture: the engine, the modules scenes may import and, under /home/, the person's files.
import { protocol } from "electron";
import fs from "node:fs/promises";
import path from "node:path";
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

async function send(file, headers = {}, edit = (body) => body) {
  const body = file && (await fs.readFile(file).catch(() => null));
  if (!body) return new Response("Not found", { status: 404 });
  return new Response(edit(body), { headers: { "Content-Type": TYPES[path.extname(file)] ?? "application/octet-stream", "Cache-Control": "no-store", ...headers } });
}

// `upload` takes the one file an export in progress may write.
export function serveOrigins(library, upload = async () => false) {
  protocol.handle("stage", async (request) => {
    const url = new URL(request.url);
    if (url.host === "app") return send(path.join(ROOT, "dist", url.pathname === "/" ? "index.html" : path.normalize(url.pathname)));
    if (url.host !== "output") return new Response("Not found", { status: 404 });
    if (request.method === "POST" && url.pathname === "/upload") return new Response(null, { status: (await upload(url.searchParams.get("name"), request)) ? 204 : 403 });
    if (url.pathname.startsWith("/vendor/")) return send(vendorFile(url.pathname));
    if (url.pathname.startsWith("/home/")) {
      return url.pathname.endsWith(".html")
        ? send(library.resolve(url.pathname), { "Content-Security-Policy": scenePolicy(OUTPUT) }, (body) => scenePage(body.toString("utf8")))
        : send(library.resolve(url.pathname));
    }
    return send(path.join(ROOT, "engine", path.normalize(url.pathname)), url.pathname.endsWith(".html") ? { "Content-Security-Policy": ENGINE_POLICY } : {});
  });
}
