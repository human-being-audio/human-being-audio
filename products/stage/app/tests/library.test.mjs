// The library is a folder. These check that the starter lands on first run and that nothing
// outside the folder can be asked for.
import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs/promises";
import os from "node:os";
import path from "node:path";
import { openLibrary } from "../main/library.mjs";

const starter = path.join(import.meta.dirname, "../starter");
const fresh = async () => openLibrary(await fs.mkdtemp(path.join(os.tmpdir(), "stage-test-")), starter);

test("first run copies the starter set, and every scene it names exists", async () => {
  const library = await fresh();
  const [name] = await library.sets();
  const set = await library.readSet(name);
  assert.equal(set.name, "Night Drive");
  for (const layer of set.layers) for (const url of Object.values(layer.scenes)) await fs.access(library.resolve(url));
  await fs.access(library.resolve(set.cut));
  await fs.access(library.resolve(set.look));
});
test("a second open does not overwrite the person's set", async () => {
  const library = await fresh();
  const [name] = await library.sets();
  await library.writeSet(name, { name: "Mine", layers: [] });
  assert.equal((await (await openLibrary(library.home, starter)).readSet(name)).name, "Mine");
});
test("scenes are listed with the name they declare and their picture", async () => {
  const { scenes, cuts } = await (await fresh()).list();
  assert.ok(scenes.length >= 6);
  assert.ok(scenes.every((scene) => scene.name && scene.thumb?.endsWith(".jpg")));
  assert.deepEqual(cuts.map((cut) => cut.name).sort(), ["Blinds", "Glitch", "Push"]);
});
test("an address cannot leave the folder", async () => {
  const library = await fresh();
  assert.equal(library.resolve("/home/../../etc/passwd"), null);
  assert.equal(library.resolve("/home/library/../../../x"), null);
  assert.equal(library.resolve("/home/%2e%2e/%2e%2e/x"), null);
  assert.ok(library.resolve("/home/library/scenes/a.html").startsWith(library.home));
});
test("a new set is empty, never reuses a file name, and is remembered once opened", async () => {
  const library = await fresh();
  const first = await library.createSet();
  const second = await library.createSet();
  assert.notEqual(first, second);
  const set = await library.readSet(first);
  assert.equal(set.name, "Untitled");
  assert.deepEqual(set.layers.map((layer) => Object.keys(layer.scenes).length), [0, 0]);
  await fs.access(library.resolve(set.cut));
  assert.equal((await library.lastSet()).file, "night-drive.json");
  await library.rememberSet(second);
  assert.equal((await library.lastSet()).file, second);
  await fs.rm(library.file("sets", second));
  assert.equal((await library.lastSet()).file, "night-drive.json");   // a remembered set that is gone falls back
});
test("a scene that cannot be read is listed under its file name with what is wrong, and hides no other", async () => {
  const library = await fresh();
  const before = (await library.list()).scenes.length;
  await fs.writeFile(library.file("library/scenes/broken-one.html"), '<script type="application/json" id="scene">{"name":"X",}</script>');
  await fs.writeFile(library.file("library/scenes/null-one.html"), '<script type="application/json" id="scene">null</script>');
  const { scenes, cuts } = await library.list();
  assert.deepEqual([scenes.length, cuts.length], [before + 2, 3]);
  const broken = scenes.find((scene) => scene.url.endsWith("/broken-one.html"));
  assert.equal(broken.name, "Broken One");
  assert.match(broken.error, /JSON/);
  assert.ok(scenes.find((scene) => scene.url.endsWith("/null-one.html")).error);
  assert.equal(scenes.filter((scene) => scene.error).length, 2);
});
test("a take that cannot be read is listed with what is wrong, and hides no other", async () => {
  const library = await fresh();
  await fs.writeFile(library.file("takes/good.take"), '{"take":1,"set":{"name":"Night Drive"},"sound":null}\n');
  await fs.writeFile(library.file("takes/empty.take"), "");
  await fs.writeFile(library.file("takes/half.take"), '{"take":1,"set":');
  const takes = await library.takes();
  assert.deepEqual(takes.filter((take) => !take.error).map((take) => [take.name, take.set]), [["good", "Night Drive"]]);
  assert.deepEqual(takes.filter((take) => take.error).map((take) => take.name).sort(), ["empty", "half"]);
});
test("a malformed set never stops the app opening, and its file is left as it was", async () => {
  const library = await fresh();
  const text = '{"name":"Mine","layers":[';
  await fs.writeFile(library.file("sets/mine.json"), text);
  await fs.writeFile(library.file("sets/list.json"), "[]");
  for (const name of ["mine.json", "list.json"]) {
    await library.rememberSet(name);
    assert.equal((await library.lastSet()).file, "night-drive.json");
  }
  assert.deepEqual((await library.listSets()).map(({ file, name, error }) => [file, name, Boolean(error)]), [["list.json", "List", true], ["mine.json", "Mine", true], ["night-drive.json", "Night Drive", false]]);
  await fs.writeFile(library.file(".stage.json"), "{");
  assert.equal((await library.lastSet()).file, "night-drive.json");
  // With no set left that reads, a new one is made beside them.
  await fs.rm(library.file("sets/night-drive.json"));
  const made = (await library.lastSet()).file;
  assert.equal((await library.readSet(made)).name, "Untitled");
  assert.equal(await fs.readFile(library.file("sets/mine.json"), "utf8"), text);
});
test("saves of a set that meet leave the last one, whole", async () => {
  const library = await fresh();
  const [name] = await library.sets();
  for (let n = 0; n < 100; n += 1) {
    const long = { name: "Long".repeat(n * 10), layers: [] }, last = { name: `Set ${n}`, layers: [] };
    await Promise.all([library.writeSet(name, long), library.writeSet(name, last), library.rememberSet("x".repeat(n)), library.rememberSet(name)]);
    assert.deepEqual(await library.readSet(name), last);
    assert.equal((await library.lastSet()).file, name);
  }
  assert.deepEqual(await library.sets(), [name]);
});
test("with every set gone the starter set comes back, and a starter scene the person changed stays changed", async () => {
  const library = await fresh();
  const scene = library.file("library/scenes", (await fs.readdir(library.file("library/scenes"))).find((name) => name.endsWith(".html")));
  await fs.writeFile(scene, "mine");
  await fs.rm(library.file("sets/night-drive.json"));
  const again = await openLibrary(library.home, starter);
  assert.deepEqual(await again.sets(), ["night-drive.json"]);
  assert.equal(await fs.readFile(scene, "utf8"), "mine");
});
test("a file has one address whatever is in its name, and it leads back to the file", async () => {
  const library = await fresh();
  const names = ["100% wild.html", "a #1 take?.html", "a%20b.html", "é & ü.html"];
  for (const name of names) await fs.writeFile(library.file("library/scenes", name), "<!doctype html>");
  const { scenes } = await library.list();
  for (const name of names) {
    const { url } = scenes.find((scene) => library.resolve(scene.url) === library.file("library/scenes", name));
    assert.equal(new URL(url, "stage://output/").pathname, url);
  }
  assert.equal(library.resolve("/home/library/scenes/100%.html"), null);
});
test("a set saved with plain addresses opens with the ones its files are listed under", async () => {
  const library = await fresh();
  for (const name of ["100% wild", "a #1 take?", "two words"]) await fs.writeFile(library.file("library/scenes", `${name}.html`), "<!doctype html>");
  await fs.writeFile(library.file("library/cuts/my cut.wgsl"), "");
  const plain = (name) => `/home/library/scenes/${name}.html`;
  await fs.writeFile(library.file("sets/old.json"), JSON.stringify({ name: "Old", cut: "/home/library/cuts/my cut.wgsl", look: null, layers: [{ name: "Back", cutBeats: 2, scenes: { 60: plain("100% wild"), 61: plain("a #1 take?"), 62: plain("two words") } }] }));
  const set = await library.readSet("old.json");
  const { scenes, cuts } = await library.list();
  for (const url of Object.values(set.layers[0].scenes)) assert.ok(scenes.some((scene) => scene.url === url), url);
  assert.ok(cuts.some((cut) => cut.url === set.cut), set.cut);
  await library.writeSet("old.json", set);
  assert.deepEqual(await library.readSet("old.json"), set);
});
test("the take being recorded is listed as that, not as one to export", async () => {
  const library = await fresh();
  for (const name of ["done", "going"]) await fs.writeFile(library.file(`takes/${name}.take`), '{"take":1,"set":{"name":"Night Drive"},"sound":null}\n');
  const recording = async (name) => (await library.takes(name)).filter((take) => take.recording).map((take) => take.name);
  assert.deepEqual(await recording("going"), ["going"]);
  assert.deepEqual(await recording(null), []);
});

test("Finder metadata and a leftover save do not count as sets", async (t) => {
  const library = await fresh();
  t.after(() => fs.rm(library.home, { recursive: true, force: true }));
  await fs.rm(library.file("sets/night-drive.json"));
  const files = [".DS_Store", "draft.json.saving"];
  for (const file of files) await fs.writeFile(library.file("sets", file), "keep");
  const again = await openLibrary(library.home, starter);
  assert.deepEqual(await again.sets(), ["night-drive.json"]);
  for (const file of files) assert.equal(await fs.readFile(library.file("sets", file), "utf8"), "keep");
});

test("reopening the last good set reads no other sets", async (t) => {
  const library = await fresh();
  t.after(() => fs.rm(library.home, { recursive: true, force: true }));
  const name = await library.createSet();
  await library.rememberSet(name);
  const read = t.mock.method(fs, "readFile");
  const last = await library.lastSet();
  assert.equal(last.file, name);
  assert.equal(last.set.name, "Untitled");
  const files = read.mock.calls.map(({ arguments: [file] }) => file).filter((file) => path.dirname(file) === library.file("sets"));
  assert.deepEqual(files, [library.file("sets", name)]);
});
