// The page's end of the cable. Each plugin instance is one link: its latest transport block, its
// recent notes and the notes it holds. Lines arrive from the app's hub, one link per track.
import { soundFromHits } from "./take.js";

const DRUMS = { kick: [36, 35], snare: [38, 40, 37], hat: [42, 44, 46] };
export const nowMicros = () => (performance.timeOrigin + performance.now()) * 1000;

const createLink = () => ({ role: 1, block: null, hits: [], lastArrival: 0, arrangement: [], heard: null, still: 0 });

// The song's beat stands still while the DAW is stopped, and a Cut played then must not. So a layer's notes are placed,
// and its Cuts timed, on a beat that also counts the time spent stopped, at the tempo: `still` beats up to the last
// block, and the time since if it was a stopped one.
const beatsStill = ({ still, block }, us) => still + (block.playing ? 0 : (Math.max(0, us - block.us) * block.bpm) / 60e6);

// What a plugin heard at its input, checked before any scene sees it. A take is a file a person can
// edit, so a bad value here must not become a NaN in every scene.
const STALE_MICROS = 5e5;
const unit = (value) => (Number.isFinite(value) ? Math.min(1, Math.max(0, value)) : 0);
const units = (values, length) => Float32Array.from({ length }, (_, i) => unit(values?.[i]));
const clean = (hear) => ({
  low: unit(hear.low), mid: unit(hear.mid), high: unit(hear.high), onset: unit(hear.onset), bright: unit(hear.bright), noise: unit(hear.noise),
  pitch: Number.isFinite(hear.pitch) ? hear.pitch : null, bands: units(hear.bands, 8), spectrum: units(hear.spectrum, 64),
});
// The last analysis holds until the next. After half a second without one the track has no sound.
const hearing = (link, now) => (link?.heard && now - link.heard.us < STALE_MICROS ? link.heard.hear : null);
const loudness = (link) => unit((link.block?.level ?? 0) * 4);

// One link per plugin instance, keyed by its id. Every line names its role (0 drums, 1 to 4 layers).
// `now` is when the line arrived: the wall clock live, the take's own clock on replay.
export function deliver(links, message, now = nowMicros()) {
  if (!links.has(message.id)) links.set(message.id, createLink());
  const link = links.get(message.id);
  link.role = message.role;
  receive(link, message, now);
}
export function connectHub(hub) {
  const links = new Map();
  hub.onLine((line) => deliver(links, JSON.parse(line)));
  return links;
}
// The instances heard from in the last second. A removed plugin simply stops counting.
export const alive = (links, now = nowMicros()) => [...links.values()].filter((link) => now - link.lastArrival < 1e6);

function receive(link, message, now = nowMicros()) {
  link.lastArrival = now;
  // A loop or a jump back in the DAW: forget the notes that are now in the future.
  if (link.block && message.ppq < link.block.ppq - 0.5) link.arrangement.length = 0;
  if (link.block) link.still = beatsStill(link, message.us);
  link.block = message;
  if (message.hear) link.heard = { us: message.us, hear: clean(message.hear) };
  for (const [on, note, channel, velocity, ppq, us] of message.notes) {
    if (on) link.hits.push({ note, channel, velocity, ppq, us });
    // Every note with its span, for the arrangement, and the song's beat it began on. Off stays Infinity while held.
    const at = ppq + beatsStill(link, us);
    if (on) link.arrangement.push({ note, ppq, on: at, off: Infinity });
    else { const held = link.arrangement.findLast((n) => n.note === note && n.off === Infinity); if (held) held.off = at; }
  }
  // What is held now, for a Stage that connected mid-note or just forgot its notes after a loop. A note that is not
  // among them is over, even if the message that ended it was lost.
  if (Array.isArray(message.held)) {
    const held = new Set(message.held.map(([note]) => note));
    for (const n of link.arrangement) if (n.off === Infinity && !held.has(n.note)) n.off = message.ppq + link.still;
    for (const [note, , began] of message.held) {
      const ppq = Math.min(began, message.ppq);
      if (!link.arrangement.some((n) => n.note === note && n.off === Infinity)) link.arrangement.push({ note, ppq, on: ppq + link.still, off: Infinity });
    }
  }
  while (link.hits.length && now - link.hits[0].us > 4e6) link.hits.shift();
  // The arrangement only ever needs the notes still held and the last few that ended.
  if (link.arrangement.length > 64) link.arrangement = link.arrangement.filter((n, i, all) => n.off === Infinity || i >= all.length - 16);
}

// One frame from the tracks heard by `now`, live or from a take, and what each layer's own track says.
// Playing tracks come first, then the order they connected in, so a stopped DAW never takes the clock
// from a playing one and two tracks claiming one layer resolve the same way every frame.
//   Position: the clock's last block, carried forward by the time since.
//   Drums:    kick, snare and hat come from the drums track's notes, never from the beat.
//   Sound:    from Stage Sound, else the drums track, else any track with sound. With none, the levels
//             are shaped from the drum notes and `hears` is false.
export function trackFrame(links, now, { n, dt, width, height, startBeat = null, clockId, layers = 0 }) {
  const tracks = alive(links, now).sort((a, b) => Number(b.block.playing) - Number(a.block.playing));
  const clock = links.get(clockId) ?? tracks[0];
  if (!clock) return null;
  const { block } = clock;
  const beatsPerMicro = block.bpm / 60e6;
  const beat = block.playing ? block.ppq + (now - block.us) * beatsPerMicro : block.ppq;
  const beatsPerBar = (block.sig[0] * 4) / block.sig[1];
  const position = ((beat % beatsPerBar) + beatsPerBar) % beatsPerBar;
  const barIndex = Math.floor(beat / beatsPerBar);
  const age = beat - (startBeat ?? beat);

  // One envelope per drum: the hit's velocity at the hit, about 5% of it half a beat later.
  const drums = tracks.find((track) => track.role === 0);
  const hits = (drums?.hits ?? []).filter((hit) => hit.us <= now);
  const envelope = (notes) => hits.reduce((peak, hit) => (notes.includes(hit.note) ? Math.max(peak, hit.velocity * Math.exp(-6 * (now - hit.us) * beatsPerMicro)) : peak), 0);
  const kick = envelope(DRUMS.kick), snare = envelope(DRUMS.snare), hat = envelope(DRUMS.hat);

  const rank = (track) => Number(track.block.playing) * 4 + (track.role === 5 ? 2 : Number(track.role === 0));
  const ears = tracks.filter((track) => hearing(track, now)).sort((a, b) => rank(b) - rank(a))[0];
  const sound = ears ? { ...hearing(ears, now), level: loudness(ears) } : soundFromHits({ kick, snare, hat, barIndex, level: loudness(drums ?? clock) });

  return {
    frame: {
      ...sound, hears: Boolean(ears), kick, snare, hat, onset: drums || !ears ? Math.max(kick, snare) : sound.onset,
      n, fps: Math.round(1 / dt), dt, t: (age * 60) / block.bpm, beat, bpm: block.bpm, sig: block.sig, width, height, seed: 1,
      phase: ((beat % 1) + 1) % 1, bar: position / beatsPerBar, beatIndex: Math.floor(position), barIndex, age,
      notes: hits.filter((hit) => (now - hit.us) * beatsPerMicro < 1)
        .map((hit) => ({ note: hit.note, velocity: hit.velocity, channel: hit.channel, age: (now - hit.us) * beatsPerMicro })),
    },
    layers: Array.from({ length: layers }, (_, i) => {
      const track = tracks.find((candidate) => candidate.role === i + 1);
      const own = hearing(track, now);
      return { notes: track?.arrangement ?? [], beat: beat + (track ? beatsStill(track, now) : 0), knobs: track && (track.block.knobs ?? track.block.macros), own: own && { ...own, level: loudness(track) } };
    }),
  };
}

// A knob at 0.5 is the scene's own default; 0 and 1 are the parameter's ends. A switch has no between.
export function applyKnobs(scene, knobs = []) {
  (scene.manifest.params ?? []).slice(0, knobs.length).forEach((param, i) => {
    const knob = knobs[i];
    const min = param.min ?? 0, max = param.max ?? 1;
    if (param.type === "boolean") scene.params[param.name] = knob === 0.5 ? Number(param.default) : Number(knob > 0.5);
    else scene.params[param.name] = knob < 0.5 ? min + (param.default - min) * knob * 2 : param.default + (max - param.default) * (knob - 0.5) * 2;
  });
}
