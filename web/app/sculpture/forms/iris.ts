// Lumenverb: eight glass iris blades encircling an acoustic core, opening on the bar as the
// Dark Velvet Noise suction swells and closing like a raised-cosine Choke door.

import type { Node } from "three/webgpu";

import type { FormBuilder } from "./index.ts";

const BLADE_COUNT = 8;

const iris: FormBuilder = ({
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
  const { Fn, float, vec3, mix, sin, cos, abs, instanceIndex, TWO_PI } = TSL;
  const { displace, printIn, filmThickness, glassMaterial, wireMaterial } =
    helpers;

  const cobalt = vec3(0.28, 0.66, 0.96);
  const aqua = vec3(0.22, 0.86, 0.78);
  const idx = instanceIndex.toFloat();
  const phase = idx.div(BLADE_COUNT).mul(TWO_PI);

  const breathe = Fn(([p]: [Node<"vec3">]) => {
    const wave = sin(U.bars.mul(TWO_PI.div(4)).add(phase)).mul(
      mix(float(0.05), float(0.16), U.slice)
    );
    const radial = mix(float(0.04), float(0.24), U.open)
      .add(wave)
      .add(U.hit.mul(0.14));
    const ripple = cos(p.x.mul(10).add(U.time.mul(1.2)).add(phase))
      .mul(U.chaos)
      .mul(0.035);
    return vec3(
      radial,
      ripple,
      sin(phase.add(U.formant.mul(TWO_PI))).mul(0.06)
    );
  });

  const { position, shaded } = displace((p) => breathe(p));
  const mat = glassMaterial({
    color: 0xd8_e8_f6,
    roughness: 0.12,
  });
  mat.positionNode = shaded;
  mat.iridescenceThicknessNode = filmThickness(220, 820);
  const seam = printIn(mat, solid);
  const tint = mix(cobalt, aqua, sin(phase).mul(0.5).add(0.5));
  mat.emissiveNode = tint
    .mul(abs(breathe(TSL.positionLocal).x).mul(0.8).add(0.04))
    .add(accent.mul(seam.mul(1.6)))
    .add(tint.mul(U.hit.mul(0.45)));

  const bladeGeo = new addons.RoundedBoxGeometry(0.68, 0.24, 0.05, 2, 0.021);
  const blades = new THREE.InstancedMesh(bladeGeo, mat, BLADE_COUNT);
  const wire = new THREE.InstancedMesh(
    new THREE.BoxGeometry(0.68, 0.24, 0.05, 6, 3, 1),
    wireMaterial(cobalt, wireOpacity),
    BLADE_COUNT
  );
  wire.material.positionNode = position;

  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const s = new THREE.Vector3(1, 1, 1);
  const v = new THREE.Vector3();
  const zAxis = new THREE.Vector3(0, 0, 1);
  for (let i = 0; i < BLADE_COUNT; i += 1) {
    const angle = (i / BLADE_COUNT) * Math.PI * 2;
    const radius = 0.68;
    v.set(
      Math.cos(angle) * radius,
      Math.sin(angle) * radius,
      (i % 2) * 0.04 - 0.02
    );
    q.setFromAxisAngle(zAxis, angle + 0.52);
    m.compose(v, q, s);
    blades.setMatrixAt(i, m);
  }
  wire.instanceMatrix = blades.instanceMatrix;

  const ringMat = new THREE.MeshStandardNodeMaterial({
    color: 0x0b_0f_16,
    metalness: 0.45,
    roughness: 0.22,
  });
  ringMat.emissiveNode = accent.mul(
    float(0.65).add(U.hit.mul(0.8)).add(printIn(ringMat, solid))
  );
  const ring = new THREE.Mesh(
    new THREE.TorusGeometry(0.98, 0.028, 12, 192),
    ringMat
  );
  group.add(blades, wire, ring);
  group.rotation.x = 0.16;

  return (dt, moving) => {
    if (moving) {
      group.rotation.y += dt * 0.12;
      group.rotation.z -= dt * 0.05;
    }
  };
};

export default iris;
