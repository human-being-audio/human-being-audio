// Files of any length: a take, its sound and its video can each be longer than one string or buffer holds, so they are
// read and written in pieces.
import fs from "node:fs/promises";
import { Readable } from "node:stream";

// The file, or the part of it a Range header asks for.
export async function fileResponse(file, range, headers = {}) {
  const handle = file && (await fs.open(file).catch(() => null));
  const stat = await handle?.stat();
  if (!stat?.isFile()) {
    await handle?.close();
    return new Response("Not found", { status: 404 });
  }
  const { size } = stat;
  const asked = /^bytes=(\d+)-(\d*)$/.exec(range ?? "");
  const start = asked ? Number(asked[1]) : 0, end = Math.min(asked?.[2] ? Number(asked[2]) : Infinity, size - 1);
  if (asked && start > end) {
    await handle.close();
    return new Response(null, { status: 416, headers: { "Content-Range": `bytes */${size}` } });
  }
  const part = asked && { "Content-Range": `bytes ${start}-${end}/${size}` };
  const about = { ...headers, "Accept-Ranges": "bytes", "Content-Length": String(end - start + 1), ...part };
  if (!size) {
    await handle.close();
    return new Response("", { headers: about });
  }
  return new Response(Readable.toWeb(handle.createReadStream({ start, end, highWaterMark: 2 ** 20 })), { status: asked ? 206 : 200, headers: about });
}

// A small file, saved whole or not at all: it is written beside the one it replaces, which a crash or a full disk leaves
// as it was. Saves of one file take turns, so the last one asked for is the one kept.
const saving = new Map();   // file -> its last save
export function saveFile(file, text, options = {}) {
  const before = saving.get(file), draft = `${file}.saving`;
  const mine = (async () => {
    await before?.catch(() => {});
    try {
      await fs.writeFile(draft, text, { ...options, flush: true });
      await fs.rename(draft, file);
    } catch (error) {
      await fs.rm(draft, { force: true });
      throw error;
    } finally {
      if (saving.get(file) === mine) saving.delete(file);
    }
  })();
  saving.set(file, mine);
  return mine;
}

// The video an export writes. It is a draft until it is whole, so a failed export leaves the last one as it was.
export async function openVideo(draft, file) {
  const handle = await fs.open(draft, "w");
  return {
    async write(position, bytes) {
      for (let done = 0; done < bytes.length;) done += (await handle.write(bytes, done, bytes.length - done, position + done)).bytesWritten;
    },
    async keep() {
      await handle.close();
      await fs.rename(draft, file);
    },
    async drop() {
      await handle.close().catch(() => {});
      await fs.rm(draft, { force: true });
    },
  };
}
