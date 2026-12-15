// Subprint: stacked obsidian slabs, one per printed generation, shearing against each other on the
// bar with resonance veins rippling across them.

import type { Node } from "three/webgpu";

import type { FormBuilder } from "./index.ts";

const strata: FormBuilder = ({
  THREE,
  TSL,
  U,
  group,
  solid,
  wireOpacity,
  accent,
  helpers,
}) => {
  const {
    Fn,
    float,
    vec3,
    mix,
    smoothstep,
    sin,
    cos,
    abs,
    instanceIndex,
    positionGeometry,
    TWO_PI,
  } = TSL;
  const { displace, printIn, filmThickness, glassMaterial, wireMaterial } =
    helpers;
  const emerald = vec3(0.08, 0.92, 0.68);
  const amber = vec3(0.98, 0.68, 0.22);
  const layers = 7;
  const idx = instanceIndex.toFloat();
  const normIdx = idx.div(float(layers - 1)).sub(0.5);
  // g is a point in its slab's own coordinates.
  const waveAt = Fn(([g]: [Node<"vec3">]) => {
    const k = mix(float(2.4), float(7), U.formant);
    const ridge = sin(g.x.mul(k).add(U.time.mul(1.1)).add(idx.mul(0.85)))
      .mul(cos(g.z.mul(k.mul(0.75)).sub(U.time.mul(0.65))))
      .mul(mix(float(0.03), float(0.13), U.open));
    const shear = sin(U.bars.mul(TWO_PI.div(4)).add(idx.mul(0.9)))
      .mul(normIdx)
      .mul(mix(float(0.08), float(0.42), U.slice));
    const pulse = U.hit.mul(0.22).mul(normIdx);
    return vec3(
      shear,
      ridge.add(pulse),
      cos(U.time.mul(0.7).add(idx)).mul(U.chaos).mul(0.18)
    );
  });
  // The inverse of each slab's matrix (set below): a point of the stack in its slab's coordinates.
  const slabScale = float(1).sub(abs(normIdx).mul(0.34));
  const slabTurn = normIdx.mul(0.36);
  const toSlab = (p: Node<"vec3">): Node<"vec3"> => {
    const y = p.y.sub(normIdx.mul(1.5));
    const c = cos(slabTurn);
    const sn = sin(slabTurn);
    return vec3(
      c.mul(p.x).sub(sn.mul(p.z)).div(slabScale),
      y,
      sn.mul(p.x).add(c.mul(p.z)).div(slabScale)
    );
  };
  const wave = waveAt(positionGeometry);
  const { position, shaded } = displace((p) => waveAt(toSlab(p)));
  const mat = glassMaterial({
    color: 0xd6_e8_e2,
    roughness: 0.15,
  });
  mat.positionNode = shaded;
  mat.iridescenceThicknessNode = filmThickness(240, 880);
  const seam = printIn(mat, solid);
  const veinMix = smoothstep(float(-0.4), float(0.4), normIdx);
  mat.emissiveNode = mix(emerald, amber, veinMix)
    .mul(abs(wave.y).mul(2.6).add(0.05))
    .add(accent.mul(seam.mul(1.6)))
    .add(emerald.mul(U.hit.mul(0.5)));
  const slabs = new THREE.InstancedMesh(
    new THREE.BoxGeometry(1.95, 0.11, 1.4, 64, 1, 46),
    mat,
    layers
  );
  const wire = new THREE.InstancedMesh(
    new THREE.BoxGeometry(1.95, 0.11, 1.4, 16, 1, 10),
    wireMaterial(emerald, wireOpacity),
    layers
  );
  wire.material.positionNode = position;
  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const s = new THREE.Vector3();
  const v = new THREE.Vector3();
  const axisY = new THREE.Vector3(0, 1, 0);
  for (let j = 0; j < layers; j += 1) {
    const t = j / (layers - 1) - 0.5;
    const scale = 1 - Math.abs(t) * 0.34;
    v.set(0, t * 1.5, 0);
    q.setFromAxisAngle(axisY, t * 0.36);
    s.set(scale, 1, scale);
    m.compose(v, q, s);
    slabs.setMatrixAt(j, m);
  }
  wire.instanceMatrix = slabs.instanceMatrix;

  const spineMat = new THREE.MeshStandardNodeMaterial({
    color: 0x09_13_16,
    metalness: 0.4,
    roughness: 0.25,
  });
  spineMat.emissiveNode = emerald
    .mul(float(0.8).add(U.hit.mul(0.8)))
    .add(accent.mul(printIn(spineMat, solid)));
  const spine = new THREE.Mesh(
    new THREE.CylinderGeometry(0.035, 0.035, 2.1, 24, 1),
    spineMat
  );
  group.add(slabs, wire, spine);
  group.rotation.x = 0.34;
  return (dt, moving) => {
    if (moving) {
      group.rotation.y += dt * 0.11;
    }
  };
};

export default strata;
