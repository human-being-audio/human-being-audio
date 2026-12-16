// Livecut Redux: two rings of bevelled slabs, the blocks of cuts. Once per bar the slabs glide to a
// new re-edit and hold; Slice sets how many slices move together, Chaos how many are cut.
//
// A hand plays it as the live slicer it is. A swipe is a blade through the stacks: every slab it
// crosses is knocked out along its path, its cut lit, and springs back into the edit. A tap
// stutters the slices under it as a beat repeat does: they jump out and fall back again and
// again, faster each time, and fade. The dock's Hit stutters the middle of every stack.

import type { Node, Vector3 } from "three/webgpu";

import { acrossEyeSq, followHand, handInGroup } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const SL = 16;
const INNER = 5;
const OUTER = 7;
const COLS = INNER + OUTER;
const COUNT = COLS * SL;
// The blade's reach either side of its path, and the slowest stroke that cuts (local units, /s):
// slower, the hand rests on the stacks.
const BLADE = 0.12;
const CUT_SPEED = 0.3;
// A cut slab takes this share of the blade's speed along its path, and some outward, up to a cap.
const SHOVE = 0.24;
const SHOVE_OUT = 0.35;
const MAX_KICK = 2.6;
// A slab is cut once a stroke, however long the blade rests on it.
const COOL = 0.15;
// Each slab's way back into the edit: a spring a little under critically damped.
const SPRING = 60;
const DAMPING = 8;
const MAX_SHIFT = 0.7;
const FLASH_FADE = 5;
// A stutter: repeats from STUTTER_FROM to STUTTER_TO a second as it fades over STUTTER_LIFE (s),
// each a jump this far out, over the slices this many either side of the one tapped.
const STUTTERS = 4;
const STUTTER_FROM = 8;
const STUTTER_TO = 28;
const STUTTER_LIFE = 0.9;
const STUTTER_JUMP = 0.22;
const STUTTER_SPAN = 2;
// A tap stutters the slab nearest it, preferring the near side of the rings.
const BEHIND = 0.25;
const REST = 1e-3;

interface Stutter {
  // Its column, or every column for the dock's Hit, and its middle slice.
  col: number;
  slice: number;
  age: number;
  phase: number;
}

// Each slab's place before the rings turn: its angle round the axis, radius and height.
const slabPlaces = (): { angle: number; radius: number; height: number }[] => {
  const places: { angle: number; radius: number; height: number }[] = [];
  for (let c = 0; c < COLS; c += 1) {
    const outerRing = c >= INNER;
    const n = outerRing ? OUTER : INNER;
    const k = outerRing ? c - INNER : c;
    const angle = (k / n) * Math.PI * 2 + (outerRing ? Math.PI / OUTER : 0);
    const radius = outerRing ? 1.32 : 0.56;
    const tall = outerRing ? 1.4 : 2.15;
    for (let j = 0; j < SL; j += 1) {
      places.push({
        angle,
        height: -tall / 2 + ((j + 0.5) * tall) / SL,
        radius,
      });
    }
  }
  return places;
};

// How far c lies from the segment a→b as the eye sees it, squared.
const segmentAcrossEyeSq = (
  c: Vector3,
  a: Vector3,
  b: Vector3,
  eye: Vector3
): number => {
  const abx = b.x - a.x;
  const aby = b.y - a.y;
  const abz = b.z - a.z;
  const abEye = abx * eye.x + aby * eye.y + abz * eye.z;
  const ab2 = abx * abx + aby * aby + abz * abz - abEye * abEye;
  const acx = c.x - a.x;
  const acy = c.y - a.y;
  const acz = c.z - a.z;
  const acEye = acx * eye.x + acy * eye.y + acz * eye.z;
  const t =
    ab2 > 1e-9
      ? Math.min(
          1,
          Math.max(0, (acx * abx + acy * aby + acz * abz - acEye * abEye) / ab2)
        )
      : 0;
  const x = acx - abx * t;
  const y = acy - aby * t;
  const z = acz - abz * t;
  const along = x * eye.x + y * eye.y + z * eye.z;
  return x * x + y * y + z * z - along * along;
};

const monoliths: FormBuilder = ({
  THREE,
  TSL,
  U,
  stage,
  hand,
  id,
  group,
  solid,
  wireOpacity,
  accent,
  helpers,
  addons,
}) => {
  const {
    Fn,
    float,
    vec3,
    mix,
    step,
    smoothstep,
    floor,
    fract,
    sin,
    cos,
    pow,
    hash,
    rotate,
    instanceIndex,
    instancedDynamicBufferAttribute,
    positionLocal,
    PI,
    TWO_PI,
  } = TSL;
  const {
    seedInt,
    deform,
    printIn,
    filmThickness,
    glassMaterial,
    wireMaterial,
  } = helpers;
  // Scaled flat per slab, the unit box's rounding reads as a fine chamfer that catches the light.
  const geo = new addons.RoundedBoxGeometry(1, 1, 1, 2, 0.16);
  const wireGeo = new THREE.BoxGeometry(1, 1, 1);

  // What the hand did to each slab, written each frame it moves: out along its radius, round its
  // ring, up, and how bright its cut shows.
  const cutData = new Float32Array(COUNT * 4);
  const cutAttribute = new THREE.InstancedBufferAttribute(cutData, 4);
  cutAttribute.setUsage(THREE.DynamicDrawUsage);
  const handCut = instancedDynamicBufferAttribute<"vec4">(cutAttribute, "vec4");

  const cutAt = (
    col: Node<"float">,
    grp: Node<"float">,
    phrase: Node<"float">
  ) => {
    const s = col.mul(97).add(grp.mul(13)).add(phrase.mul(7919)).add(seedInt);
    const cut = step(float(0.84).sub(U.chaos.mul(0.45)), hash(s));
    return {
      cut,
      push: hash(s.add(2))
        .mul(float(0.04).add(U.chaos.mul(0.16)))
        .mul(cut),
      slide: hash(s.add(1))
        .sub(0.5)
        .mul(float(0.2).add(U.chaos.mul(0.5)))
        .mul(cut),
    };
  };
  const i = instanceIndex.toFloat();
  const col = floor(i.div(SL));
  const sl = i.sub(col.mul(SL));
  const ring = step(INNER - 0.5, col);
  const k = col.sub(ring.mul(INNER));
  const a = k
    .div(mix(float(INNER), float(OUTER), ring))
    .mul(TWO_PI)
    .add(ring.mul(PI.div(OUTER)));
  const gs = pow(float(2), floor(mix(float(3.99), float(0), U.slice)));
  const grp = floor(sl.div(gs));
  const phrase = floor(U.bars);
  const glide = smoothstep(0, 0.42, fract(U.bars));
  const a0 = cutAt(col, grp, phrase);
  const a1 = cutAt(col, grp, phrase.add(1));
  const cutAmt = mix(a0.cut, a1.cut, glide);
  const openK = mix(float(0.55), float(1.6), U.open);

  const pos = Fn(() => {
    const dir = vec3(cos(a), 0, sin(a));
    const tan = vec3(sin(a).negate(), 0, cos(a));
    const slide = mix(a0.slide, a1.slide, glide).mul(openK).add(handCut.y);
    const push = mix(a0.push, a1.push, glide)
      .mul(openK)
      .add(U.hit.mul(0.22))
      .add(handCut.x);
    const p = positionLocal
      .add(tan.mul(slide))
      .add(dir.mul(push))
      .add(vec3(0, handCut.z, 0));
    const ang = U.bars
      .mul(TWO_PI.div(32))
      .mul(mix(float(1), float(-0.6), ring));
    return deform(rotate(p, vec3(0, ang, 0)));
  })();

  const mat = glassMaterial({ roughness: 0.16 });
  mat.positionNode = pos;
  mat.iridescenceThicknessNode = filmThickness(240, 820);
  const seam = printIn(mat, solid);
  mat.emissiveNode = accent
    .mul(cutAmt.mul(0.16).add(seam.mul(1.6)).add(U.hit.mul(0.5)))
    .add(mix(accent, vec3(1), 0.45).mul(handCut.w.mul(1.6)));
  const mesh = new THREE.InstancedMesh(geo, mat, COUNT);
  const wire = new THREE.InstancedMesh(
    wireGeo,
    wireMaterial(accent, wireOpacity),
    COUNT
  );
  wire.material.positionNode = pos;

  const places = slabPlaces();
  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const s = new THREE.Vector3();
  const v = new THREE.Vector3();
  const axisY = new THREE.Vector3(0, 1, 0);
  for (const [n, place] of places.entries()) {
    const outerRing = n >= INNER * SL;
    const h = (outerRing ? 1.4 : 2.15) / SL;
    const w = outerRing ? 0.17 : 0.24;
    v.set(
      Math.cos(place.angle) * place.radius,
      place.height,
      Math.sin(place.angle) * place.radius
    );
    q.setFromAxisAngle(axisY, -place.angle);
    s.set(w, h * 0.86, w * 0.62);
    m.compose(v, q, s);
    mesh.setMatrixAt(n, m);
  }
  wire.instanceMatrix = mesh.instanceMatrix;
  group.add(mesh, wire);
  group.rotation.x = 0.22;

  // Each slab's shift from its place (out, round, up), its speed, its cut's glow and its cooldown.
  const shift = new Float32Array(COUNT * 3);
  const speed = new Float32Array(COUNT * 3);
  const glow = new Float32Array(COUNT);
  const cool = new Float32Array(COUNT);
  const stutters: Stutter[] = Array.from({ length: STUTTERS }, () => ({
    age: STUTTER_LIFE,
    col: 0,
    phase: 0,
    slice: 0,
  }));
  let nextStutter = 0;

  const follower = followHand(hand, stage, id);
  const turn = new THREE.Quaternion();
  const point = new THREE.Vector3();
  const lastPoint = new THREE.Vector3();
  const flick = new THREE.Vector3();
  const eye = new THREE.Vector3();
  const centre = new THREE.Vector3();
  let restless = false;

  // Where slab n stands now, in the group's frame, and which way its radius and ring run.
  const out = { x: 0, z: 0 };
  const round = { x: 0, z: 0 };
  const placeSlab = (n: number): void => {
    const place = places[n];
    if (place === undefined) {
      return;
    }
    const outerRing = n >= INNER * SL;
    const spin = U.bars.value * ((Math.PI * 2) / 32) * (outerRing ? -0.6 : 1);
    const angle = place.angle - spin;
    out.x = Math.cos(angle);
    out.z = Math.sin(angle);
    round.x = -out.z;
    round.z = out.x;
    const r = shift[n * 3] ?? 0;
    const t = shift[n * 3 + 1] ?? 0;
    centre.set(
      out.x * (place.radius + r) + round.x * t,
      place.height + (shift[n * 3 + 2] ?? 0),
      out.z * (place.radius + r) + round.z * t
    );
  };

  // The blade's stroke since the last frame cuts every slab it passes near.
  const swipe = (): void => {
    const along = flick.dot(eye);
    const sx = flick.x - eye.x * along;
    const sy = flick.y - eye.y * along;
    const sz = flick.z - eye.z * along;
    const fast = Math.hypot(sx, sy, sz);
    if (fast < CUT_SPEED) {
      return;
    }
    const kick = Math.min(MAX_KICK, fast * SHOVE) / fast;
    for (let n = 0; n < COUNT; n += 1) {
      if ((cool[n] ?? 0) > 0) {
        continue;
      }
      placeSlab(n);
      if (segmentAcrossEyeSq(centre, lastPoint, point, eye) > BLADE * BLADE) {
        continue;
      }
      speed[n * 3] =
        (speed[n * 3] ?? 0) +
        (sx * out.x + sz * out.z) * kick +
        fast * kick * SHOVE_OUT;
      speed[n * 3 + 1] =
        (speed[n * 3 + 1] ?? 0) + (sx * round.x + sz * round.z) * kick;
      speed[n * 3 + 2] = (speed[n * 3 + 2] ?? 0) + sy * kick;
      glow[n] = Math.max(glow[n] ?? 0, Math.min(1, fast / 1.5));
      cool[n] = COOL;
    }
  };

  const stutterAt = (column: number, slice: number): void => {
    const stutter = stutters[nextStutter];
    nextStutter = (nextStutter + 1) % STUTTERS;
    if (stutter !== undefined) {
      stutter.col = column;
      stutter.slice = slice;
      stutter.age = 0;
      stutter.phase = 0;
    }
  };

  // A tap stutters the slab nearest it.
  const tap = (): void => {
    let best = -1;
    let bestGap = Number.POSITIVE_INFINITY;
    for (let n = 0; n < COUNT; n += 1) {
      placeSlab(n);
      const gap =
        acrossEyeSq(centre, point, eye) + (centre.dot(eye) < 0 ? BEHIND : 0);
      if (gap < bestGap) {
        bestGap = gap;
        best = n;
      }
    }
    if (best >= 0) {
      stutterAt(Math.floor(best / SL), best % SL);
    }
  };

  // Slab n springs back toward its place in the edit; true while it still moves.
  const springBack = (n: number, dt: number): boolean => {
    let moving = false;
    for (let d = 0; d < 3; d += 1) {
      const at = n * 3 + d;
      const x = shift[at] ?? 0;
      let vel = speed[at] ?? 0;
      vel += (-SPRING * x - DAMPING * vel) * dt;
      const next = Math.max(-MAX_SHIFT, Math.min(MAX_SHIFT, x + vel * dt));
      const still = Math.abs(next) < REST && Math.abs(vel) < REST;
      shift[at] = still ? 0 : next;
      speed[at] = still ? 0 : vel;
      moving ||= !still;
    }
    return moving;
  };

  // How far the stutters throw slab n out now, and how bright they light it.
  const stutterOf = (n: number): { outward: number; lit: number } => {
    const column = Math.floor(n / SL);
    const slice = n % SL;
    let outward = 0;
    let lit = 0;
    for (const stutter of stutters) {
      const reach = 1 - Math.abs(slice - stutter.slice) / (STUTTER_SPAN + 1);
      if (
        stutter.age < STUTTER_LIFE &&
        (stutter.col < 0 || stutter.col === column) &&
        reach > 0
      ) {
        const fade = (1 - stutter.age / STUTTER_LIFE) ** 1.5 * reach;
        const fall = 1 - (stutter.phase % 1);
        outward += STUTTER_JUMP * fade * fall * fall;
        lit += fade * fall ** 4;
      }
    }
    return { lit, outward };
  };

  // Every slab springs back into the edit; stutters add their jumps on top. Writes what moved.
  const settle = (dt: number): boolean => {
    let moving = false;
    for (let n = 0; n < COUNT; n += 1) {
      cool[n] = Math.max(0, (cool[n] ?? 0) - dt);
      const cut = (glow[n] ?? 0) * Math.exp(-FLASH_FADE * dt);
      glow[n] = cut < REST ? 0 : cut;
      moving = springBack(n, dt) || moving;
      const { outward, lit } = stutterOf(n);
      cutData[n * 4] = (shift[n * 3] ?? 0) + outward;
      cutData[n * 4 + 1] = shift[n * 3 + 1] ?? 0;
      cutData[n * 4 + 2] = shift[n * 3 + 2] ?? 0;
      cutData[n * 4 + 3] = Math.min(1.5, (glow[n] ?? 0) + lit);
      moving ||= cutData[n * 4 + 3] > 0;
    }
    for (const stutter of stutters) {
      if (stutter.age < STUTTER_LIFE) {
        const rate =
          STUTTER_FROM +
          (STUTTER_TO - STUTTER_FROM) * (stutter.age / STUTTER_LIFE);
        stutter.phase += rate * dt;
        stutter.age += dt;
        moving = true;
      }
    }
    cutAttribute.needsUpdate = true;
    return moving;
  };

  return {
    busy: () => follower.holding() || restless,
    update: (dt) => {
      const now = follower.step();
      if (now.held || now.tapped) {
        handInGroup(hand, group, turn, point, flick, eye);
        if (now.pressed) {
          lastPoint.copy(point);
        }
      }
      if (now.held) {
        swipe();
        restless = true;
      }
      if (now.tapped) {
        tap();
        follower.flash(0.25);
        restless = true;
      }
      if (now.hit) {
        stutterAt(-1, (SL - 1) / 2);
        restless = true;
      }
      lastPoint.copy(point);
      if (restless) {
        restless = settle(dt);
      }
    },
  };
};

export default monoliths;
