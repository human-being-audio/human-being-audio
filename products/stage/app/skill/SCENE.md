---
name: stage-scenes
description: Write tempo-locked visual scenes, 2D or 3D, for Stage. A scene is one HTML file that Stage drives with musical time and the song's own sound. Use when asked to create or edit a Stage scene.
---

# Stage scenes

A scene is one HTML file. Stage loads it in a frame, feeds it musical time and sound once per video frame, and layers it with other scenes over black. The same file plays live beside a DAW and renders offline to video, so the picture must depend only on what Stage gives you.

A scene never knows the song. It is cut in and out at any point, over any drum pattern, at any tempo. **React to the hits Stage reports. Never work out where a drum "should" be from the beat.**

Draw with whatever suits the request: HTML and CSS, SVG, a 2D canvas, raw WebGL or WebGPU, or three.js, which Stage includes (see "3D"). For anything with depth, solid objects, lights or a camera, use three.js.

## What Stage gives you, in this order, every frame

**1. CSS custom properties on `<html>`.** Unitless numbers that inherit. Use them in `calc()`.

| Property | Value |
| --- | --- |
| `--kick` `--snare` `--hat` | One envelope per drum, from the drums track's notes. Jumps to the hit's velocity (up to 1), then decays to about 5% of it half a beat later. **Use these for anything that should hit.** 0 when the song has no drums track. |
| `--onset` | The stronger of kick and snare. With no drums track, any attack heard in the sound instead. Use it for a main hit that should also work without drum notes. |
| `--low` `--mid` `--high` | 0 to 1 loudness of the song's bass, mids and highs. A bassline moves `--low` as much as a kick does, so use these for swell and weight, not for hits. |
| `--level` | 0 to 1 overall loudness. |
| `--bright` | 0 to 1, dark to bright: where the middle of the sound's spectrum sits. A filter opening raises it. |
| `--noise` | 0 to 1, tone to noise. A pure note is near 0, a cymbal or a riser is high. |
| `--pitch` | The note heard in the sound, as a MIDI number with a fraction (60 is middle C). 0 when no clear pitch is heard. |
| `--hears` | 1 when a track sends Stage its sound. 0 when none does: then `--low` to `--noise` are shaped from the drum notes and `--pitch` stays 0. |
| `--beat` | Song position in beats, fractional. Beat 0 is a bar line. It does not restart when your scene is cut in, and it stands still while the DAW is stopped. |
| `--phase` | 0 to 1 across the current beat, then it jumps back to 0. |
| `--bar` | 0 to 1 across the current bar, then it jumps back to 0. Follows the time signature. |
| `--bpm` | Tempo. |
| `--age` | Beats since this scene was cut in. Use it for intros. |
| `--t` | The same in seconds. |
| `--progress` | 0 to 1 across the `bars` your manifest declares, counted from the cut, then it stays at 1. Use it for a scene that tells a story. 0 if you declare none. |
| `--<name>` | One per parameter you declare. |

**2. A `frame` event on `window`.** `event.detail` holds the same values without the dashes (`kick`, `snare`, `hat`, `onset`, `low`, `mid`, `high`, `level`, `bright`, `noise`, `beat`, `phase`, `bar`, `bpm`, `age`, `t`, `progress`), with `hears` as true or false and `pitch` as `null` when no pitch is heard, plus what CSS cannot carry:

| Field | Value |
| --- | --- |
| `n`, `fps`, `dt` | Frame index (it does not restart at a cut), frame rate, seconds since the last frame. |
| `beatIndex`, `barIndex`, `sig` | Whole beat in the bar (0-based), whole bar (0-based), time signature such as `[4, 4]`. |
| `width`, `height` | Output size in device pixels. Set `canvas.width` and `canvas.height` to these and stretch the canvas to the viewport with CSS. `stage/3d` does this for you. |
| `seed` | An integer. Seed your own generator from it. |
| `bands` | `Float32Array(8)`, 0 to 1, low to high. |
| `spectrum` | `Float32Array(64)`, 0 to 1, low to high. |
| `own` | What this layer's own track hears, or `null` when that track has no sound: `{ low, mid, high, level, onset, bright, noise, pitch, bands, spectrum }`. The person can put a bass or a vocal on it. Prefer it when the request is about one instrument: `const hear = f.own ?? f`. |
| `notes` | The drums track's recent notes: `[{ note, velocity, channel, age }]`. `velocity` is 0 to 1, `age` is beats since the note started. A note stays listed for one beat. Kick is 36, snare 38, closed hat 42. |
| `params` | `{ name: value }` for the parameters you declared. |

**3. The animation clock.** Stage pauses every CSS animation and Web Animation, including animations of registered custom properties, and sets its time to `beat × 1s`. So write durations in beats. `animation: spin 4s linear infinite` turns once per bar in 4/4 at any tempo and stays on the bar line, because time 0 is a bar line. A negative `animation-delay` shifts the phase: `-1s` starts one beat in. For other time signatures use `--bar`.

Use the clock for motion that belongs to the grid: sweeps, rotations, counters. Use the drum envelopes for hits, and the sound for everything that should breathe with the song.

## The manifest

One JSON block in the file. `scene` is the contract version, currently 1.

```html
<script type="application/json" id="scene">
{ "scene": 1, "name": "Pulse Ring", "backdrop": false,
  "params": [
    { "name": "hue", "type": "number", "default": 200, "min": 0, "max": 360 },
    { "name": "mirror", "type": "boolean", "default": 0 }
  ] }
</script>
```

- Each parameter becomes a `--name` property and a `params.name` value. The first eight are also knobs the person can turn, automate and modulate from the DAW while the scene plays, so make them worth moving, and read them every frame.
- Types are `number` (with `min` and `max`) and `boolean` (0 or 1).
- `backdrop` is `true` only if the scene paints every pixel. Otherwise leave the page background transparent so scenes layer.
- `"bars": 8` is optional, and sets the length of `--progress`.

## Rules

1. **React, never predict.** Hits come from `--kick`, `--snare`, `--hat`, `--onset` or `notes`. Do not compute hit times from `beat`, `phase`, `bar` or keyframe percentages. Stage tests every scene by moving the drums.
2. **Same inputs, same pixels.** Never use `Date`, `performance.now`, `requestAnimationFrame`, `setTimeout`, `setInterval`, `setAnimationLoop`, `THREE.Clock`, `THREE.Timer`, `Math.random` or CSS `transition`. Draw only inside the `frame` handler. For randomness, seed your own generator, or use the one `stage/3d` gives you.
3. **One file, nothing external.** No network, CDN, web fonts or image URLs. The only imports are the ones in "3D". Use system font stacks, inline SVG and data URIs.
4. **Small DOM, dense canvas.** Keep the page under about 200 elements. Draw dense visuals on a `<canvas>`.
5. **Frames arrive in order.** Prefer computing the picture from the current frame's values alone. If you keep state (particles, trails), advance it only in the `frame` handler, using `dt`. The page is not reloaded when your scene is cut in again, so start that state over when `age` is less than it was on the last frame.
6. **Async setup** such as a WebGPU device: assign the promise to `window.ready`. Stage waits for it before the first frame.
7. **Fill the viewport.** Use `vw`, `vh`, `vmin`. Any aspect ratio may be used.

## Example

```html
<!doctype html>
<meta charset="utf-8">
<title>Pulse Ring</title>
<script type="application/json" id="scene">
{ "scene": 1, "name": "Pulse Ring", "backdrop": false,
  "params": [ { "name": "hue", "type": "number", "default": 200, "min": 0, "max": 360 } ] }
</script>
<style>
  html, body { margin: 0; height: 100%; overflow: hidden; }
  body { display: grid; place-items: center; }
  canvas { position: fixed; inset: 0; width: 100%; height: 100%; }
  .ring {
    width: 40vmin; aspect-ratio: 1; border-radius: 50%;
    border: calc(1vmin + var(--snare) * 5vmin) solid hsl(calc(var(--hue) * 1deg) 90% 60%);  /* snare thickens it */
    scale: calc(1 + var(--kick) * 0.6);       /* kick swells it */
    rotate: calc(var(--bar) * 1turn);         /* grid: one turn per bar */
    opacity: calc(0.7 + var(--level) * 0.3);  /* the song's loudness lights it */
  }
</style>
<canvas id="c"></canvas>
<div class="ring"></div>
<script>
  const c = document.getElementById('c'), g = c.getContext('2d');
  addEventListener('frame', ({ detail: f }) => {
    if (c.width !== f.width) { c.width = f.width; c.height = f.height; }
    g.clearRect(0, 0, c.width, c.height);
    g.fillStyle = `hsl(${f.params.hue} 90% 60% / .5)`;
    const w = c.width / f.spectrum.length;
    f.spectrum.forEach((v, i) => g.fillRect(i * w, c.height, w * 0.8, -v * c.height * 0.3));
  });
</script>
```

The CSS half needs no JavaScript. A scene with no `frame` listener is valid. The example is deliberately plain: do not copy its ring.

## 3D

Stage includes three.js r188. Import it in a `<script type="module">`. These are the only imports that work, and no import map is needed:

```js
import { stage3d, seeded, THREE } from "stage/3d";                                        // Stage's own helper
import * as THREE from "three";                                                           // the same three.js
import { RoundedBoxGeometry } from "three/addons/geometries/RoundedBoxGeometry.js";       // any three.js addon, by its usual path
```

Anything that loads a file (textures, models, fonts, HDR images) will not work: there is no network. Build geometry in code, and draw textures and lettering on a 2D canvas for a `THREE.CanvasTexture`. `three/webgpu` and TSL are not included.

`stage3d(options)` sets up a renderer sized to the output, a camera, lights, reflections, bloom and film tone mapping, all repeatable. Use it unless you need something it cannot do.

| Option | Default | Meaning |
| --- | --- | --- |
| `background` | `null` | A colour, for a `backdrop` scene. `null` is transparent, and the glow still shows over the layer below. |
| `fog` | `null` | `[colour, near, far]`. |
| `camera`, `target`, `fov`, `near`, `far` | `[0,0,8]`, `[0,0,0]`, 50, 0.1, 400 | The camera, where it looks, and its lens. |
| `exposure` | 1 | Overall brightness. |
| `bloom`, `bloomRadius`, `bloomThreshold` | 0.6, 0.5, 0.8 | Glow around what is brighter than the threshold. `bloom: 0` turns it off. |
| `environment` | 0.5 | How strongly a soft studio reflects in metal and gloss. Metal is black without it. |
| `lights`, `shadows` | `true`, `false` | A key light and a rim light, and whether the key casts shadows. |
| `seed` | 1 | For `random`. |

It returns:

| Field | What it does |
| --- | --- |
| `frame(draw)` | Calls `draw(f)` for every frame, then draws the world once. Do not render yourself. |
| `scene`, `camera`, `renderer`, `key`, `rim`, `bloom` | The three.js objects, to move and change in `draw`. `bloom.strength` is the glow. |
| `random()`, `random.range(a, b)`, `random.pick(list)` | A seeded generator. Use it to build the world, not inside `draw`. `seeded(n)` makes another. |
| `instances(geometry, material, count, place, tint)` | Many copies in one draw, already in the scene. `place(object, i, f)` sets each copy's `position`, `rotation` and `scale`, and `tint(colour, i, f)`, if given, its colour. Call its `update(f)` in `draw`. |
| `addPass(pass)` | Adds a three.js post-processing pass before the final colour. |

What makes 3D look good here:

- **Hits need size.** Move geometry, light or the camera enough that a still frame shows the kick. A light that only gets a little brighter does not read.
- **Glow is a spice.** Multiply an emissive or basic colour by 1.5 to 3 for a hit and return to under 1 between hits. Higher values turn the frame white.
- **Contrast.** One strong light, dark materials with `metalness` near 1 and `roughness` of 0.2 to 0.4, and a coloured `rim` beat many lights.
- **Move the camera slowly.** Drift with `f.beat` or `f.age`, and add a small push on the kick.
- **Many copies, one shape.** Use `instances` for anything over about 20 objects. A few thousand simple copies are fine; keep each frame's script under about 5 ms.

```html
<!doctype html>
<meta charset="utf-8">
<title>Slab Field</title>
<script type="application/json" id="scene">
{ "scene": 1, "name": "Slab Field", "backdrop": true,
  "params": [
    { "name": "hue", "type": "number", "default": 320, "min": 0, "max": 360 },
    { "name": "throw", "type": "number", "default": 1, "min": 0, "max": 2 }
  ] }
</script>
<style>html, body { margin: 0; height: 100%; overflow: hidden; background: #08070c; }</style>
<script type="module">
  import { stage3d, THREE } from "stage/3d";
  const s = stage3d({ background: 0x08070c, fog: [0x08070c, 8, 34], camera: [0, 4, 11], fov: 45, seed: 3 });

  // Each slab picks its place, its weight and its part of the spectrum once.
  const slabs = Array.from({ length: 240 }, () => ({
    x: s.random.range(-9, 9), z: s.random.range(-18, 4), weight: s.random.range(0.3, 1), band: Math.floor(s.random.range(0, 40)),
  }));
  const metal = new THREE.MeshStandardMaterial({ color: 0x2a2833, metalness: 0.9, roughness: 0.3 });
  const field = s.instances(new THREE.BoxGeometry(0.7, 1, 0.7), metal, slabs.length, (o, i, f) => {
    const p = slabs[i];
    const height = 0.4 + p.weight + f.spectrum[p.band] * 1.2;                 // the song's spectrum raises it
    o.position.set(p.x, height / 2 + f.kick * p.weight * 1.8 * f.params.throw, p.z);   // the kick throws it up
    o.rotation.y = p.weight * 6 + f.snare * p.weight;                         // the snare twists it
    o.scale.y = height;
  });
  const floor = new THREE.Mesh(new THREE.PlaneGeometry(80, 80).rotateX(-Math.PI / 2), new THREE.MeshStandardMaterial({ color: 0x0c0b12, roughness: 0.5, metalness: 0.5 }));
  s.scene.add(floor);

  s.frame((f) => {
    field.update(f);
    s.rim.color.setHSL(f.params.hue / 360, 1, 0.6);
    s.rim.intensity = 3 + f.snare * 14;                                       // the snare lights them from behind
    s.camera.position.set(Math.sin(f.beat * 0.04) * 3, 4 - f.kick * 0.4, 11);
    s.camera.lookAt(0, 1, -3);
  });
</script>
```

## Before you finish

- Would the scene still hit correctly if the kick and snare swapped places, or the pattern were four-on-the-floor? If not, rule 1 is broken.
- Search the file for every word in rule 2.
- Check that nothing loads from a URL.
- Check that each `animation` duration is a whole or simple fraction of beats.
