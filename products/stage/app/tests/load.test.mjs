// What the output page does with a set that names a file which is broken or gone.
import test from "node:test";
import assert from "node:assert/strict";
import { compileParts, problems, sceneOrEmpty, shaderOrBuiltIn } from "../engine/load.js";

globalThis.location = { href: "stage://output/index.html?set=x" };

// A stand-in for the frame a scene loads in. `pages` holds what the app's own server would answer: a page it has
// served always carries `stageErrors`, and its "Not found" does not.
function frame(pages) {
  let loaded;
  return {
    addEventListener: (type, run) => { if (type === "load") loaded = run; },
    set src(address) {
      const { manifest = "{}", ...page } = pages[address] ?? {};
      const body = { cleared: false };
      this.contentWindow = {
        CSS: { registerProperty() {} }, ...page,
        document: { body, getElementById: () => ({ textContent: manifest }), fonts: { ready: Promise.resolve() }, documentElement: { replaceChildren: () => { body.cleared = true; } } },
      };
      queueMicrotask(loaded);
    },
  };
}
const HOME = "/home/library/scenes/";
const PAGES = {
  [`${HOME}good.html`]: { stageErrors: [], manifest: '{"name":"Good","bars":2,"params":[{"name":"glow","default":0.4}]}' },
  [`${HOME}torn.html`]: { stageErrors: [], manifest: '{"name":"Torn",}' },
  [`${HOME}thrown.html`]: { stageErrors: [], get ready() { return Promise.reject(new Error("no such texture")); } },
  [`${HOME}stuck.html`]: { stageErrors: [], ready: new Promise(() => {}) },
  [`${HOME}slip.html`]: { stageErrors: ["ReferenceError: x is not defined"] },
};
const load = async (...names) => {
  const faults = [], scenes = [];
  for (const name of names) scenes.push(await sceneOrEmpty(frame(PAGES), HOME + name, faults));
  return { faults, scenes };
};

test("a scene that does not load plays as an empty one, and the scenes around it load", async () => {
  const { faults, scenes: [first, torn, thrown, last] } = await load("good.html", "torn.html", "thrown.html", "good.html");
  for (const good of [first, last]) assert.deepEqual([good.manifest.name, good.params], ["Good", { glow: 0.4 }]);
  for (const empty of [torn, thrown]) assert.deepEqual([empty.manifest, empty.params, empty.errors, empty.win.stageErrors], [{}, {}, [], undefined]);
  assert.equal(torn.url, `${HOME}torn.html`);
  assert.equal(faults.length, 2);
  assert.equal(faults[0].url, `${HOME}torn.html`);
  assert.match(faults[0].message, /^torn\.html did not load: .*JSON/);
  assert.equal(faults[1].message, "thrown.html did not load: no such texture");
});
test("a scene that never finishes loading is empty too, and says so, while the others load beside it", async (t) => {
  t.mock.timers.enable({ apis: ["setInterval"] });
  const faults = [];
  const [stuck, good] = ["stuck.html", "good.html"].map((name) => sceneOrEmpty(frame(PAGES), HOME + name, faults));
  assert.equal((await good).manifest.name, "Good");
  assert.deepEqual(faults, []);
  for (let second = 0; second < 8; second += 1) t.mock.timers.tick(1000);
  const { manifest, url } = await stuck;
  assert.deepEqual([manifest, url], [{}, `${HOME}stuck.html`]);
  assert.deepEqual(faults, [{ url: `${HOME}stuck.html`, message: "stuck.html did not load: it had not finished after 8 seconds" }]);
});
test("a scene whose file is gone, or is no scene file, is empty too, and says so", async () => {
  const { faults, scenes: [gone, picture] } = await load("gone.html", "picture.jpg");
  for (const empty of [gone, picture]) assert.deepEqual([empty.manifest, empty.errors, empty.win.stageErrors], [{}, [], undefined]);
  assert.deepEqual(faults.map(({ message }) => message), ["gone.html did not load: the file is missing", `picture.jpg did not load: not a scene file: ${HOME}picture.jpg`]);
});
test("what is wrong with the picture names each file once", async () => {
  const { faults, scenes } = await load("torn.html", "slip.html", "slip.html", "good.html");
  const said = problems(faults, ["the device ran out"], scenes);
  assert.equal(said.length, 3);
  assert.match(said[0], /^torn\.html did not load/);
  assert.equal(said[1], "the device ran out");
  assert.equal(said[2], "slip.html: ReferenceError: x is not defined");
});
test("a Cut or a Look that is gone, or cannot be asked for, gives way to the built-in one", async (t) => {
  t.mock.method(globalThis, "fetch", async (url) => {
    if (url.startsWith("https:")) throw new TypeError("Failed to fetch");
    return url === "/home/library/cuts/gone.wgsl" ? new Response("Not found", { status: 404 }) : new Response(`fn of ${url}`);
  });
  const faults = [], push = "/home/library/cuts/push.wgsl";
  const builtIn = (name) => ({ url: null, source: `fn of ${name}`, builtIn: `fn of ${name}` });
  assert.deepEqual(await shaderOrBuiltIn(push, "cut.wgsl", faults), { url: push, source: `fn of ${push}`, builtIn: "fn of cut.wgsl" });
  assert.deepEqual(await shaderOrBuiltIn(null, "cut.wgsl", faults), builtIn("cut.wgsl"));
  assert.deepEqual(faults, []);
  assert.deepEqual(await shaderOrBuiltIn("/home/library/cuts/gone.wgsl", "cut.wgsl", faults), builtIn("cut.wgsl"));
  assert.deepEqual(await shaderOrBuiltIn("https://example.com/a.wgsl", "look.wgsl", faults), builtIn("look.wgsl"));
  assert.deepEqual(faults.map(({ message }) => message), ["gone.wgsl did not load: the file is missing", "a.wgsl did not load: Failed to fetch"]);
});

// A stand-in for the compiler: a line that says "bad" is an error, and so is a name declared twice.
const compiler = async (cut, look) => {
  const code = `stage\n${cut}\nstage\n${look}`;
  const lines = code.split("\n");
  const at = lines.findIndex((line, i) => line === "bad" || (line.startsWith("fn ") && lines.indexOf(line) < i));
  return { module: `${cut}|${look}`, code, error: at === -1 ? undefined : { lineNum: at + 1, message: `no ${lines[at]}` } };
};
const part = (name, source) => ({ url: source && `/home/library/${name}.wgsl`, source: source ?? `own ${name}`, builtIn: `own ${name}` });
const compiled = async (cut, look) => {
  const faults = [];
  const { module, error } = await compileParts(compiler, [part("cut", cut), part("look", look)], faults);
  return [module, error, ...faults.map(({ message }) => message)];
};

test("a Cut or a Look that does not compile gives way to the built-in one, by name and line", async () => {
  assert.deepEqual(await compiled("a", "b"), ["a|b", undefined]);
  assert.deepEqual(await compiled(null, null), ["own cut|own look", undefined]);
  assert.deepEqual(await compiled("a\nbad", "b"), ["own cut|b", undefined, "cut.wgsl did not load: line 2: no bad"]);
  assert.deepEqual(await compiled("a", "b\nb\nbad"), ["a|own look", undefined, "look.wgsl did not load: line 3: no bad"]);
  assert.deepEqual(await compiled("bad", "bad"), ["own cut|own look", undefined, "cut.wgsl did not load: line 1: no bad", "look.wgsl did not load: line 1: no bad"]);
});
test("a Cut and a Look that use one name twice: the Look gives way", async () => {
  assert.deepEqual(await compiled("fn wobble", "b\nfn wobble"), ["fn wobble|own look", undefined, "look.wgsl did not load: line 2: no fn wobble"]);
});
