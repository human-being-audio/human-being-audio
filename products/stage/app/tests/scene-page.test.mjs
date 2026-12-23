// What a scene file may use, and what Stage adds to it as it is served.
import test from "node:test";
import assert from "node:assert/strict";
import { lintScene } from "../main/lint.mjs";
import { scenePage, vendorFile } from "../main/scene-page.mjs";

test("only Stage's own modules may be imported", () => {
  const scene = (code) => `<script type="module">${code}</script>`;
  for (const ok of [`import * as THREE from "three"`, `import { stage3d, THREE } from 'stage/3d';`, `import { RoundedBoxGeometry } from "three/addons/geometries/RoundedBoxGeometry.js"`, `import{Mesh}from"three"`]) assert.deepEqual(lintScene(scene(ok)), [], ok);
  for (const bad of [`import x from "https://cdn.example/three.js"`, `import "./other.js"`, `const m = await import("d3")`, `export { a } from "lodash"`, `import x from "three/webgpu"`, `import x from "three/addons/../../x.js"`]) assert.equal(lintScene(scene(bad)).length, 1, bad);
});
test("clocks, timers and loops of a scene's own are named", () => {
  assert.deepEqual(lintScene("Date.now(); requestAnimationFrame(f); Math.random()"), ["Date", "requestAnimationFrame", "Math.random"]);
  assert.deepEqual(lintScene("renderer.setAnimationLoop(draw); const c = new THREE.Clock()"), ["setAnimationLoop", "THREE.Clock or THREE.Timer"]);
  assert.deepEqual(lintScene(`<script type="importmap">{}</script>`), ["importmap (Stage adds it)"]);
  assert.deepEqual(lintScene(`<img src="https://example.com/a.png">`), ["external URL"]);
  assert.deepEqual(lintScene("const updateDate = 1; el.style.transitionless = 2;"), []);
});
test("the served page carries the import map, on the file's own first line", () => {
  const page = scenePage("<!doctype html>\n<title>A</title>\n");
  assert.ok(/^<!doctype html><script>/.test(page));
  assert.ok(page.indexOf('type="importmap"') < page.indexOf("<title>"));
  assert.equal(page.split("\n").length, 3);
  assert.ok(scenePage("<title>no doctype</title>").startsWith("<script>"));
});
test("the vendor folder serves its modules and nothing else", () => {
  for (const ok of ["/vendor/three/three.module.js", "/vendor/three/three.core.js", "/vendor/three/addons/postprocessing/EffectComposer.js", "/vendor/stage-3d.js", "/vendor/mediabunny.min.mjs"]) assert.ok(vendorFile(ok), ok);
  for (const bad of ["/vendor/three/addons/../../../package.json", "/vendor/three/addons/%2e%2e/%2e%2e/package.json", "/vendor/three/addons/x.html", "/vendor/react/index.js", "/vendor/"]) assert.equal(vendorFile(bad), null, bad);
});
