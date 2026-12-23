// Stand-in tracks, for a run with no plug-ins built: a drums track, two layers and the mix, sending
// the lines the Stage plug-ins send, at the pace they send them. The mix carries sound and what was
// heard in it; the second layer hears a bass of its own.
import net from "node:net";
import fs from "node:fs/promises";

const RATE = 48000, BLOCK = 480, BPM = 120;
const PATTERN = [[0, 36, 1], [1, 38, 0.9], [2.5, 36, 1], [3, 38, 0.9], ...Array.from({ length: 8 }, (_, i) => [i / 2, 42, 0.6])];
const CLIPS = { 1: [[0, 9, 60], [8, 18, 64], [17, 30, 65]], 2: [[4, 12, 60], [14, 30, 62]] };
const BASS = [33, 33, 40, 36];

export async function playTracks(hubFile, seconds) {
  const { port, soundPort, token } = JSON.parse(await fs.readFile(hubFile, "utf8"));
  const connect = (to) => new Promise((resolve, reject) => { const socket = net.connect(to, "127.0.0.1", () => resolve(socket)); socket.on("error", reject); });
  const line = await connect(port), sound = await connect(soundPort);
  for (const socket of [line, sound]) socket.on("error", () => {});
  sound.write(`${JSON.stringify({ token, id: "mix", sound: { channels: 2, frame: 0, rate: RATE } })}\n`);
  const perBlock = (BLOCK / RATE) * (BPM / 60), start = Date.now();
  let block = 0, stopped = false;
  const since = (beat, note) => Math.min(...PATTERN.filter((hit) => hit[1] === note).map(([at]) => (((beat - at) % 4) + 4) % 4));

  function send(id, role, ppq, us, extra) {
    line.write(`${JSON.stringify({ token, id, role, us, ppq, bpm: BPM, playing: true, sig: [4, 4], level: 0.12, knobs: Array(8).fill(0.5), notes: [], held: [], ...extra })}\n`);
  }
  function one() {
    const ppq = block * perBlock, us = Math.round((start + (block * BLOCK * 1000) / RATE) * 1000), to = ppq + perBlock;
    const at = (beat) => [beat, us + Math.round(((beat - ppq) * 60e6) / BPM)];
    const hits = PATTERN.flatMap(([beat, note, velocity]) => { const next = beat + Math.ceil((ppq - beat) / 4 - 1e-9) * 4; return next >= ppq - 1e-9 && next < to - 1e-9 ? [[1, note, 1, velocity, ...at(next)], [0, note, 1, 0, ...at(next)]] : []; });
    send("drums", 0, ppq, us, { notes: hits });
    const kick = Math.exp(-6 * since(ppq, 36)), snare = Math.exp(-7 * since(ppq, 38)), hat = Math.exp(-9 * since(ppq, 42));
    const pitch = BASS[Math.floor(ppq) % 4] + Math.sin(ppq * Math.PI * 2) * 0.3;
    const hear = {
      low: 0.35 + 0.5 * kick, mid: 0.15 + 0.6 * snare, high: 0.1 + 0.5 * hat, onset: Math.max(kick, snare), bright: 0.3 + 0.4 * snare, noise: 0.1 + 0.6 * snare, pitch,
      bands: Array.from({ length: 8 }, (_, i) => (i < 3 ? 0.3 + 0.5 * kick : i < 6 ? 0.2 + 0.5 * snare : 0.1 + 0.5 * hat)),
      spectrum: Array.from({ length: 64 }, (_, i) => Math.max(0, Math.exp(-(((i - 8) / 8) ** 2)) * (0.4 + 0.5 * kick) + Math.exp(-(((i - 30) / 14) ** 2)) * snare * 0.7 + Math.exp(-(((i - 54) / 8) ** 2)) * hat * 0.5)),
    };
    for (const role of [1, 2]) {
      const notes = CLIPS[role].flatMap(([on, off, note]) => [[1, on, note], [0, off, note]].filter(([, beat]) => beat >= ppq && beat < to).map(([kind, beat, note]) => [kind, note, 1, 1, ...at(beat)]));
      const held = CLIPS[role].filter(([on, off]) => on < to && off >= to).map(([on, , note]) => [note, 1, on]);
      send(`layer${role}`, role, ppq, us, { notes, held, ...(role === 2 && { hear: { ...hear, high: 0, noise: 0.05 } }) });
    }
    send("mix", 5, ppq, us, { frame: block * BLOCK, hear });
    const samples = new Float32Array(BLOCK * 2);
    for (let i = 0; i < BLOCK; i += 1) samples[i * 2] = samples[i * 2 + 1] = 0.5 * kick * Math.sin((2 * Math.PI * 55 * (block * BLOCK + i)) / RATE);
    sound.write(Buffer.from(samples.buffer));
    block += 1;
  }
  const timer = setInterval(() => {
    while (!stopped && Date.now() - start >= (block * BLOCK * 1000) / RATE) { one(); if ((block * BLOCK) / RATE >= seconds) stopped = true; }
    if (stopped) { clearInterval(timer); line.end(); sound.end(); }
  }, 4);
  return { kill() { stopped = true; } };
}
