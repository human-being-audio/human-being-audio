// Orbit Tension: four orbital glass node rings linked by opposing counter-rotating spiral filaments
// around a glowing central morph core that warps and accelerates with Swirl and Chaos.

import type { FormBuilder } from "./index.ts";

const RIBBON_SEGMENTS = 18;

const vortex: FormBuilder = ({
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
    sin,
    cos,
    abs,
    instanceIndex,
    positionLocal,
    TWO_PI,
  } = TSL;
  const { deform, printIn, filmThickness, glassMaterial, wireMaterial } =
    helpers;

  const violet = vec3(0.68, 0.36, 0.96);
  const cyan = vec3(0.26, 0.84, 0.94);
  const idx = instanceIndex.toFloat();
  const norm = idx.div(RIBBON_SEGMENTS - 1);

  const displace = Fn(() => {
    const angle = norm.mul(TWO_PI.mul(2)).add(U.bars.mul(TWO_PI.div(4)));
    const swirlAmp = mix(float(0.05), float(0.18), U.slice).add(
      U.hit.mul(0.14)
    );
    const orbit = vec3(
      cos(angle).mul(swirlAmp),
      sin(angle.mul(1.5).add(U.formant.mul(TWO_PI))).mul(
        mix(float(0.04), float(0.16), U.open)
      ),
      sin(angle).mul(swirlAmp)
    );
    const flutter = sin(
      positionLocal.x.mul(7).add(U.time.mul(1.8)).add(norm.mul(TWO_PI))
    )
      .mul(U.chaos)
      .mul(0.035);
    return orbit.add(vec3(0, flutter, 0));
  })();

  const pos = deform(positionLocal.add(displace));
  const mat = glassMaterial({
    color: 0xe8_dc_f8,
    flatShading: true,
    roughness: 0.14,
  });
  mat.positionNode = pos;
  mat.iridescenceThicknessNode = filmThickness(280, 820);
  const seam = printIn(mat, solid);
  const tint = mix(violet, cyan, norm);
  mat.emissiveNode = tint
    .mul(abs(displace.y).mul(2.1).add(0.08))
    .add(accent.mul(seam.mul(1.6)))
    .add(cyan.mul(U.hit.mul(0.45)));

  const shardGeo = new THREE.BoxGeometry(0.18, 0.055, 0.12, 2, 2, 2);
  const shards = new THREE.InstancedMesh(shardGeo, mat, RIBBON_SEGMENTS);
  const wire = new THREE.InstancedMesh(
    new THREE.BoxGeometry(0.18, 0.055, 0.12, 1, 1, 1),
    wireMaterial(violet, wireOpacity),
    RIBBON_SEGMENTS
  );
  wire.material.positionNode = pos;

  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const e = new THREE.Euler();
  const s = new THREE.Vector3();
  const v = new THREE.Vector3();
  for (let i = 0; i < RIBBON_SEGMENTS; i += 1) {
    const t = i / (RIBBON_SEGMENTS - 1);
    const arm = i % 2 === 0 ? 0 : Math.PI;
    const theta = arm + t * Math.PI * 2.4;
    const radius = 0.26 + 0.72 * t;
    const y = (t - 0.5) * 0.76 * (i % 2 === 0 ? 1 : -1);
    v.set(Math.cos(theta) * radius, y, Math.sin(theta) * radius);
    e.set(0.32 * Math.sin(theta), -theta, 0.45 * t);
    q.setFromEuler(e);
    const scale = 0.65 + 0.65 * Math.sin(t * Math.PI);
    s.set(scale, 1, scale);
    m.compose(v, q, s);
    shards.setMatrixAt(i, m);
  }
  wire.instanceMatrix = shards.instanceMatrix;

  const ringMat = glassMaterial({
    color: 0xd8_e8_f8,
    opacity: 0.72,
    roughness: 0.1,
    transparent: true,
  });
  ringMat.emissiveNode = mix(cyan, violet, float(0.5)).mul(
    float(0.24).add(U.hit.mul(0.5))
  );
  const ringGeo = new THREE.TorusGeometry(0.22, 0.026, 10, 64);
  const nodeOffsets: readonly (readonly [number, number, number])[] = [
    [-0.68, 0.34, 0.24],
    [0.68, -0.34, 0.24],
    [-0.68, -0.34, -0.24],
    [0.68, 0.34, -0.24],
  ];
  for (const [nx, ny, nz] of nodeOffsets) {
    const ring = new THREE.Mesh(ringGeo, ringMat);
    ring.position.set(nx, ny, nz);
    ring.lookAt(0, 0, 0);
    group.add(ring);
  }

  const coreMat = new THREE.MeshStandardNodeMaterial({
    color: 0x16_12_22,
    metalness: 0.6,
    roughness: 0.15,
  });
  coreMat.emissiveNode = accent.mul(
    float(0.85).add(U.hit.mul(0.95)).add(printIn(coreMat, solid))
  );
  const core = new THREE.Mesh(new THREE.OctahedronGeometry(0.2, 2), coreMat);

  group.add(shards, wire, core);
  group.rotation.x = 0.24;

  return (dt, moving) => {
    if (moving) {
      group.rotation.y += dt * 0.22;
      core.rotation.y -= dt * 0.48;
      core.rotation.z += dt * 0.24;
    }
  };
};

export default vortex;
