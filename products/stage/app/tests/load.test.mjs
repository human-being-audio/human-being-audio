// What the output page does with a set that names a file which is broken or gone.
import test from "node:test";
import assert from "node:assert/strict";
import { problems, sceneOrEmpty, shaderOrBuiltIn } from "../engine/load.js";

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
  const errors = [], scenes = [];
  for (const name of names) scenes.push(await sceneOrEmpty(frame(PAGES), HOME + name, errors));
  return { errors, scenes };
};

test("a scene that does not load plays as an empty one, and the scenes around it load", async () => {
  const { errors, scenes: [first, torn, thrown, last] } = await load("good.html", "torn.html", "thrown.html", "good.html");
  for (const good of [first, last]) assert.deepEqual([good.manifest.name, good.params], ["Good", { glow: 0.4 }]);
  for (const empty of [torn, thrown]) assert.deepEqual([empty.manifest, empty.params, empty.errors, empty.win.stageErrors], [{}, {}, [], undefined]);
  assert.equal(torn.url, `${HOME}torn.html`);
  assert.equal(errors.length, 2);
  assert.match(errors[0], /^torn\.html did not load: .*JSON/);
  assert.equal(errors[1], "thrown.html did not load: no such texture");
});
test("a scene that never finishes loading is empty too, and says so, while the others load beside it", async (t) => {
  t.mock.timers.enable({ apis: ["setInterval"] });
  const errors = [];
  const [stuck, good] = ["stuck.html", "good.html"].map((name) => sceneOrEmpty(frame(PAGES), HOME + name, errors));
  assert.equal((await good).manifest.name, "Good");
  assert.deepEqual(errors, []);
  for (let second = 0; second < 8; second += 1) t.mock.timers.tick(1000);
  const { manifest, url } = await stuck;
  assert.deepEqual([manifest, url], [{}, `${HOME}stuck.html`]);
  assert.deepEqual(errors, ["stuck.html did not load: it had not finished after 8 seconds"]);
});
test("a scene whose file is gone is empty too, and says so", async () => {
  const { errors, scenes: [gone] } = await load("gone.html");
  assert.deepEqual([errors, gone.errors, gone.doc.body.cleared], [[], ["the file is missing"], true]);
});
test("what is wrong with the picture names each file once", async () => {
  const { errors, scenes } = await load("torn.html", "slip.html", "slip.html", "good.html");
  const said = problems(errors, scenes);
  assert.equal(said.length, 2);
  assert.match(said[0], /^torn\.html did not load/);
  assert.equal(said[1], "slip.html: ReferenceError: x is not defined");
});
test("a Cut or a Look that is gone, or cannot be asked for, gives way to the built-in one", async (t) => {
  t.mock.method(globalThis, "fetch", async (url) => {
    if (url.startsWith("https:")) throw new TypeError("Failed to fetch");
    return url === "/home/library/cuts/gone.wgsl" ? new Response("Not found", { status: 404 }) : new Response(`fn of ${url}`);
  });
  const errors = [];
  assert.equal(await shaderOrBuiltIn("/home/library/cuts/push.wgsl", "cut.wgsl", errors), "fn of /home/library/cuts/push.wgsl");
  assert.equal(await shaderOrBuiltIn(null, "cut.wgsl", errors), "fn of cut.wgsl");
  assert.deepEqual(errors, []);
  assert.equal(await shaderOrBuiltIn("/home/library/cuts/gone.wgsl", "cut.wgsl", errors), "fn of cut.wgsl");
  assert.equal(await shaderOrBuiltIn("https://example.com/a.wgsl", "look.wgsl", errors), "fn of look.wgsl");
  assert.deepEqual(errors, ["gone.wgsl did not load: the file is missing", "a.wgsl did not load: Failed to fetch"]);
});
