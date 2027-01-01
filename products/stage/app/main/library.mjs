// Everything a person owns in Stage is plain files under one folder (~/Music/Stage):
//   library/scenes/*.html   library/cuts/*.wgsl   library/looks/*.wgsl   each with an optional .jpg beside it
//   sets/<name>.json        per layer, which note plays which scene; plus the set's Cut and Look.
//                           The file's name never changes, so takes can refer to it; the set's own
//                           name is inside and can be changed freely.
//   takes/<name>.take       a recorded play-through, with <name>.wav if a track had sound
//   exports/*.mp4
// The output page reads these at /home/<path>. Nothing outside the folder is ever served.
import fs from "node:fs/promises";
import path from "node:path";
import { homeAddress, withAddresses } from "../engine/address.js";
import { saveFile } from "./files.mjs";

const KINDS = { scenes: ".html", cuts: ".wgsl", looks: ".wgsl" };
const words = (name) => name.replace(/[-_]+/g, " ").replace(/\b\w/g, (letter) => letter.toUpperCase());
const why = (error) => String(error.message ?? error);
const exists = (file) => fs.access(file).then(() => true, () => false);

export async function openLibrary(home, starter) {
  for (const folder of ["library/scenes", "library/cuts", "library/looks", "sets", "takes", "exports", ".drafts"]) await fs.mkdir(path.join(home, folder), { recursive: true });
  const sets = async () => (await fs.readdir(path.join(home, "sets"))).filter((name) => name.endsWith(".json")).sort();
  // First run: the starter set and the files it uses. It is the first run again when every set is gone, so a file that
  // is there, which the person may have changed, stays.
  if (!(await sets()).length) await fs.cp(starter, home, { recursive: true, force: false });

  const file = (...parts) => path.join(home, ...parts);

  // A scene says its own name in its manifest. Anything else is named after its file, and so is a scene that cannot
  // be read, with why in `error`.
  async function describe(kind, name) {
    const item = {
      kind, url: homeAddress("library", kind, name + KINDS[kind]), name: words(name), bars: null,
      thumb: (await exists(file("library", kind, `${name}.jpg`))) ? homeAddress("library", kind, `${name}.jpg`) : null,
    };
    try {
      const source = await fs.readFile(file("library", kind, name + KINDS[kind]), "utf8");
      const manifest = kind === "scenes" ? JSON.parse(/<script[^>]*id=["']scene["'][^>]*>([\s\S]*?)<\/script>/.exec(source)?.[1] ?? "{}") : {};
      return { ...item, name: typeof manifest.name === "string" ? manifest.name : item.name, bars: manifest.bars ?? null };
    } catch (error) {
      return { ...item, error: why(error) };
    }
  }
  // Its first line alone: a long take is more text than one string can hold.
  async function takeHeader(name) {
    const handle = await fs.open(file("takes", `${name}.take`));
    const { value: first } = await handle.readLines()[Symbol.asyncIterator]().next().finally(() => handle.close());
    if (!first) throw new Error("the file is empty");
    return JSON.parse(first);
  }
  async function describeTake(name) {
    const take = { name: name.slice(0, -5), set: null, made: 0, seconds: null };
    try {
      take.made = (await fs.stat(file("takes", name))).mtimeMs;
      const header = await takeHeader(take.name);
      const sound = header.sound && (await fs.stat(file("takes", header.sound.file)).catch(() => null));
      return { ...take, set: header.set?.name ?? header.set ?? null, seconds: sound ? (sound.size - 44) / (header.sound.channels * 4) / header.sound.rate : null };
    } catch (error) {
      return { ...take, error: why(error) };
    }
  }

  return {
    home, file, address: homeAddress, takeHeader, kinds: KINDS,
    // The file behind a /home/... address, or null if the address leaves the folder.
    resolve(pathname) {
      let named;
      try { named = decodeURIComponent(pathname.replace(/^\/home\//, "")); } catch { return null; }
      const target = path.normalize(path.join(home, named));
      return target.startsWith(home + path.sep) ? target : null;
    },
    async list() {
      const all = {};
      for (const kind of Object.keys(KINDS)) {
        const names = (await fs.readdir(file("library", kind))).filter((name) => name.endsWith(KINDS[kind])).sort();
        all[kind] = await Promise.all(names.map((name) => describe(kind, name.slice(0, -KINDS[kind].length))));
      }
      return all;
    },
    sets,
    // A new, empty set: two layers, the first Cut in the library, no Look. Returns its file name.
    async createSet() {
      const taken = new Set(await fs.readdir(file("sets")));
      let name = "untitled.json";
      for (let n = 2; taken.has(name); n += 1) name = `untitled-${n}.json`;
      const cuts = (await fs.readdir(file("library", "cuts"))).filter((cut) => cut.endsWith(".wgsl")).sort();
      const first = cuts.includes("push.wgsl") ? "push.wgsl" : cuts[0];
      await saveFile(file("sets", name), `${JSON.stringify({
        name: "Untitled", cut: first ? homeAddress("library", "cuts", first) : null, look: null,
        layers: [{ name: "Back", cutBeats: 2, scenes: {} }, { name: "Front", cutBeats: 1, scenes: {} }],
      }, null, 2)}\n`);
      return name;
    },
    // Every set, by file, with the name inside it. One that cannot be read has its file's name, and why in `error`.
    async listSets() {
      return Promise.all((await this.sets()).map((name) => this.readSet(name).then((set) => ({ file: name, name: set.name }), (error) => ({ file: name, name: words(name.slice(0, -5)), error: why(error) }))));
    },
    // Which set was open last, so the app comes back to it. If it cannot be read, the first that can, or a new one.
    async lastSet() {
      const remembered = await fs.readFile(file(".stage.json"), "utf8").then((text) => JSON.parse(text).set).catch(() => null);
      const names = await sets();
      const at = names.indexOf(remembered);
      if (at > 0) names.unshift(...names.splice(at, 1));
      for (const name of names) {
        const set = await this.readSet(name).catch(() => null);
        if (set) return { file: name, set };
      }
      const created = await this.createSet();
      return { file: created, set: await this.readSet(created) };
    },
    rememberSet: (name) => saveFile(file(".stage.json"), JSON.stringify({ set: name })),
    async readSet(name) {
      const set = JSON.parse(await fs.readFile(file("sets", name), "utf8"));
      if (typeof set?.name !== "string" || !Array.isArray(set.layers) || !set.layers.every((layer) => layer?.scenes)) throw new Error("it is not a Stage set");
      return withAddresses(set);
    },
    writeSet: (name, set) => saveFile(file("sets", name), `${JSON.stringify(set, null, 2)}\n`),
    // Takes, newest first, each with its length when it has sound. One that cannot be read has why in `error`, and the
    // one being recorded, if its name is given, says so.
    async takes(recording = null) {
      const names = (await fs.readdir(file("takes"))).filter((name) => name.endsWith(".take"));
      return (await Promise.all(names.map(describeTake))).map((take) => ({ ...take, recording: take.name === recording })).sort((a, b) => b.made - a.made);
    },
  };
}
