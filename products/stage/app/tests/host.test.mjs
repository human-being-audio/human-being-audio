// Which addresses the output page loads as a scene. A set names them, and a set can come from anyone.
import test from "node:test";
import assert from "node:assert/strict";
import { sceneFile } from "../engine/host.js";

const page = "stage://output/index.html?set=x";

test("a scene file in the person's folder loads, with the version its address carries", () => {
  assert.equal(sceneFile("/home/library/scenes/a.html", page), "library/scenes/a.html");
  assert.equal(sceneFile("/home/library/scenes/a%20b.html?v=2", page), "library/scenes/a%20b.html?v=2");
  assert.equal(sceneFile("stage://output/home/sets/x/a.html", page), "sets/x/a.html");
});
test("no other address loads", () => {
  for (const url of [
    "javascript:alert(1)", "javascript:alert(1)//home/a.html", "data:text/html,<script>1</script>", "https://example.com/home/a.html", "//elsewhere/home/a.html",
    "stage://app/home/a.html", "/score.html", "/home/../score.html", "/home/%2e%2e/score.html", "/home/sets/a.json", "http://[", "", null, undefined, {},
  ]) assert.equal(sceneFile(url, page), null, String(url));
});
