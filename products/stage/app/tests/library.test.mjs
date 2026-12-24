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
  assert.equal(await library.lastSet(), "night-drive.json");
  await library.rememberSet(second);
  assert.equal(await library.lastSet(), second);
  await fs.rm(library.file("sets", second));
  assert.equal(await library.lastSet(), "night-drive.json");   // a remembered set that is gone falls back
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
    assert.equal(await library.lastSet(), "night-drive.json");
  }
  assert.deepEqual((await library.listSets()).map(({ file, name, error }) => [file, name, Boolean(error)]), [["list.json", "List", true], ["mine.json", "Mine", true], ["night-drive.json", "Night Drive", false]]);
  await fs.writeFile(library.file(".stage.json"), "{");
  assert.equal(await library.lastSet(), "night-drive.json");
  // With no set left that reads, a new one is made beside them.
  await fs.rm(library.file("sets/night-drive.json"));
  const made = await library.lastSet();
  assert.equal((await library.readSet(made)).name, "Untitled");
  assert.equal(await fs.readFile(library.file("sets/mine.json"), "utf8"), text);
});
