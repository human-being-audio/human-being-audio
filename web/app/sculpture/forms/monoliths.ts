// Livecut Redux: two rings of bevelled slabs, the blocks of cuts. Once per bar the slabs glide to a
// new re-edit and hold; Slice sets how many slices move together, Chaos how many are cut.

import type { Node } from "three/webgpu";

import type { FormBuilder } from "./index.ts";

const monoliths: FormBuilder = ({
  THREE,
  TSL,
  U,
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
  const SL = 16;
  const inner = 5;
  const outer = 7;
  const cols = inner + outer;
  const count = cols * SL;
  // Scaled flat per slab, the unit box's rounding reads as a fine chamfer that catches the light.
  const geo = new addons.RoundedBoxGeometry(1, 1, 1, 4, 0.16);
  const wireGeo = new THREE.BoxGeometry(1, 1, 1);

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
  const ring = step(inner - 0.5, col);
  const k = col.sub(ring.mul(inner));
  const a = k
    .div(mix(float(inner), float(outer), ring))
    .mul(TWO_PI)
    .add(ring.mul(PI.div(outer)));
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
    const slide = mix(a0.slide, a1.slide, glide).mul(openK);
    const push = mix(a0.push, a1.push, glide).mul(openK).add(U.hit.mul(0.22));
    const p = positionLocal.add(tan.mul(slide)).add(dir.mul(push));
    const ang = U.bars
      .mul(TWO_PI.div(32))
      .mul(mix(float(1), float(-0.6), ring));
    return deform(rotate(p, vec3(0, ang, 0)));
  })();

  const mat = glassMaterial({ roughness: 0.16 });
  mat.positionNode = pos;
  mat.iridescenceThicknessNode = filmThickness(240, 820);
  const seam = printIn(mat, solid);
  mat.emissiveNode = accent.mul(
    cutAmt.mul(0.16).add(seam.mul(1.6)).add(U.hit.mul(0.5))
  );
  const mesh = new THREE.InstancedMesh(geo, mat, count);
  const wire = new THREE.InstancedMesh(
    wireGeo,
    wireMaterial(accent, wireOpacity),
    count
  );
  wire.material.positionNode = pos;

  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const s = new THREE.Vector3();
  const v = new THREE.Vector3();
  const axisY = new THREE.Vector3(0, 1, 0);
  for (let c = 0; c < cols; c += 1) {
    const outerRing = c >= inner;
    const n = outerRing ? outer : inner;
    const kk = outerRing ? c - inner : c;
    const ang = (kk / n) * Math.PI * 2 + (outerRing ? Math.PI / outer : 0);
    const R = outerRing ? 1.32 : 0.56;
    const H = outerRing ? 1.4 : 2.15;
    const w = outerRing ? 0.17 : 0.24;
    for (let j = 0; j < SL; j += 1) {
      const h = H / SL;
      v.set(Math.cos(ang) * R, -H / 2 + (j + 0.5) * h, Math.sin(ang) * R);
      q.setFromAxisAngle(axisY, -ang);
      s.set(w, h * 0.86, w * 0.62);
      m.compose(v, q, s);
      mesh.setMatrixAt(c * SL + j, m);
    }
  }
  wire.instanceMatrix = mesh.instanceMatrix;
  group.add(mesh, wire);
  group.rotation.x = 0.22;
};

export default monoliths;
