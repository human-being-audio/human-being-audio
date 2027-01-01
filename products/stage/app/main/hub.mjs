// The hub: every Stage Link instance connects here. Loopback only. The ports and a token go in a
// file only this user can read; anything that does not start with the token ends its connection.
//   lines port: one JSON line per audio block (transport, notes, knobs), passed on unparsed.
//   sound port: one header line, then the sound at that plugin's input as raw float samples.
// It also records takes: the lines as they arrived, plus the sound from the same moment as a WAV.
import net from "node:net";
import fs from "node:fs";
import path from "node:path";
import readline from "node:readline";
import { randomBytes } from "node:crypto";
import { once } from "node:events";
import { takeTurns } from "./job.mjs";

const listen = (server) => new Promise((resolve) => server.listen(0, "127.0.0.1", () => resolve(server.address().port)));
const opened = async (file) => { const stream = fs.createWriteStream(file, { flags: "wx" }); await once(stream, "open"); return stream; };
const finished = (stream) => new Promise((resolve) => stream.end(resolve));

async function drop(stream) {
  stream.destroy();
  await fs.promises.rm(stream.path, { force: true });
}

async function openTake(folder, stamp, withSound) {
  for (let n = 1; ; n += 1) {
    const name = n === 1 ? stamp : `${stamp} ${n}`;
    let events;
    try {
      events = await opened(path.join(folder, `${name}.take`));
      const wav = withSound ? await opened(path.join(folder, `${name}.wav`)) : null;
      return { name, events, wav };
    } catch (error) {
      if (events) await drop(events);
      if (error.code !== "EEXIST") throw error;
      if ((await fs.promises.lstat(error.path)).isDirectory()) throw new Error(`EISDIR: expected a file at ${error.path}`);
    }
  }
}

// A size past what the header's 32 bits count is written as all ones, which readers take as "to the end of the file".
const size32 = (bytes) => Math.min(bytes, 0xffffffff);
export function wavHeader(rate, channels, bytes) {
  const header = Buffer.alloc(44);
  header.write("RIFF", 0); header.writeUInt32LE(size32(36 + bytes), 4); header.write("WAVEfmt ", 8);
  header.writeUInt32LE(16, 16); header.writeUInt16LE(3, 20); header.writeUInt16LE(channels, 22);   // 3 = float
  header.writeUInt32LE(rate, 24); header.writeUInt32LE(rate * channels * 4, 28); header.writeUInt16LE(channels * 4, 32);
  header.writeUInt16LE(32, 34); header.write("data", 36); header.writeUInt32LE(size32(bytes), 40);
  return header;
}

// `ended` is told why a take ended by itself.
export async function startHub(file, deliver, ended = () => {}) {
  const token = randomBytes(16).toString("hex");
  const prefix = `{"token":"${token}",`;
  const sockets = new Set();
  const sources = new Map();   // plugin id -> its sound: { rate, channels, bytes } with bytes the stream position so far
  let take = null, closing = null;   // the take being recorded, and how the last one closed
  // Starting a take waits for its files, so what begins or ends one waits its turn: none is open that nobody will finish.
  const inTurn = takeTurns();
  const accept = (socket) => {
    sockets.add(socket);
    socket.setNoDelay(true);
    socket.on("error", () => {});
    socket.on("close", () => sockets.delete(socket));
  };

  const lines = net.createServer((socket) => {
    accept(socket);
    readline.createInterface({ input: socket }).on("line", (line) => {
      if (!line.startsWith(prefix)) return socket.destroy();
      deliver(line);
      if (take) { take.events.write(`{${line.slice(prefix.length)}\n`); take.lines += 1; }
    });
  });

  const sound = net.createServer((socket) => {
    accept(socket);
    let head = Buffer.alloc(0);
    let source = null;
    socket.on("data", (chunk) => {
      if (!source) {
        head = Buffer.concat([head, chunk]);
        const end = head.indexOf(10);
        if (end < 0) return;
        const line = head.subarray(0, end).toString();
        if (!line.startsWith(prefix)) return socket.destroy();
        const { id, sound: { rate, channels, frame } } = JSON.parse(line);
        source = { id, rate, channels, bytes: frame * channels * 4 };
        sources.set(id, source);
        // A plug-in that comes back at a new rate can be here before its old stream has closed.
        socket.on("close", () => sources.get(id) === source && sources.delete(id));
        chunk = head.subarray(end + 1);
      }
      // A take keeps this plugin's sound from the stream position it started on. Its file has one rate, so it ends
      // where the rate changes. Sound lost with a broken connection is silence there: the picture finds its place by
      // counting samples.
      if (take?.sound?.id === source.id && source.rate !== take.sound.rate) take.sound.ended = true;
      if (take?.sound?.id === source.id && !take.sound.ended) {
        const ahead = source.bytes - take.sound.from - take.sound.bytes;
        const kept = ahead > 0 ? Buffer.concat([Buffer.alloc(ahead), chunk]) : chunk.subarray(Math.min(chunk.length, -ahead));
        take.wav.write(kept);
        take.sound.bytes += kept.length;
      }
      source.bytes += chunk.length;
    });
  });

  // Another Stage Screen may have put its own address there since.
  async function withdraw() {
    if ((await fs.promises.readFile(file, "utf8").catch(() => "")).includes(token)) await fs.promises.rm(file, { force: true });
  }
  async function close(done) {
    await finished(done.events);
    if (!done.wav) return { lines: done.lines, seconds: null };
    await finished(done.wav);
    // Whole frames only, and the real sizes in the header. A full disk can have kept less than was sent.
    const wavFile = path.join(done.folder, done.sound.file);
    const kept = Math.min(done.sound.bytes, Math.max(0, (await fs.promises.stat(wavFile)).size - 44));
    const bytes = kept - (kept % done.sound.frameBytes);
    await fs.promises.truncate(wavFile, 44 + bytes);
    const handle = await fs.promises.open(wavFile, "r+");
    await handle.write(wavHeader(done.sound.rate, done.sound.channels, bytes), 0, 44, 0);
    await handle.close();
    return { lines: done.lines, seconds: bytes / done.sound.frameBytes / done.sound.rate };
  }

  // How the take closed, or the last one if none is being recorded.
  function end() {
    const done = take;
    take = null;
    if (done) closing = close(done);
    return closing;
  }

  // A disk that fills, or is taken away, ends the take with what was written by then.
  function lost(done, error) {
    if (take !== done) return;
    take = null;
    closing = close(done).catch(() => ({ lines: done.lines, seconds: null }));
    ended(error.message);
  }

  await fs.promises.writeFile(file, JSON.stringify({ port: await listen(lines), soundPort: await listen(sound), token }), { mode: 0o600 });

  return {
    // Start a take: <name>.take holds a header and then every line, <name>.wav the sound of the
    // plugin the app names (it knows which tracks are playing; the hub never parses lines).
    // `about` goes into the header, so a take says which set it was played on. One is recorded at a time: a take
    // still open is finished first, as when the page was reloaded and forgot it.
    record: (folder, stamp, soundId, about = {}) => inTurn(async () => {
      await end()?.catch(() => {});   // what became of that one must not stop this one
      await fs.promises.mkdir(folder, { recursive: true });
      const { name, events, wav } = await openTake(folder, stamp, sources.has(soundId));
      // From here to the take nothing waits, so no sound arrives in between.
      const source = wav && sources.get(soundId);
      const frameBytes = source ? source.channels * 4 : 0;
      const from = source ? Math.ceil(source.bytes / frameBytes) * frameBytes : 0;
      const header = { take: 1, ...about, sound: source && { id: source.id, file: `${name}.wav`, rate: source.rate, channels: source.channels, frame: from / frameBytes } };
      events.write(`${JSON.stringify(header)}\n`);
      if (source) wav.write(wavHeader(source.rate, source.channels, Infinity));   // until `close`, so a crash leaves a file that plays
      const mine = take = { name, began: Date.now(), folder, events, wav: source ? wav : null, lines: 0, sound: source && { id: source.id, from, bytes: 0, frameBytes, rate: source.rate, channels: source.channels, file: header.sound.file } };
      for (const stream of [events, wav]) stream?.on("error", (error) => lost(mine, error));
      if (wav && !source) await drop(wav);   // its plug-in left as the file opened
      return name;
    }),
    finish: () => inTurn(end),
    // The name of the take being recorded, or null.
    get recording() {
      return take?.name ?? null;
    },
    // When it began, in milliseconds since 1970, or null.
    get began() {
      return take?.began ?? null;
    },
    // Stopping: hang up on every plugin, or the process cannot exit while they are connected, and finish the take.
    async stop() {
      for (const socket of sockets) socket.destroy();
      lines.close();
      sound.close();
      await withdraw();
      await this.finish();
    },
  };
}
