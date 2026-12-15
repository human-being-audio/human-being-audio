// Hitglide: sixteen accelerating ballistic hit pillars compressing along a parabolic rhythm-to-pitch
// arc across a glowing cyan 30 Hz fusion horizon, terminating in a vertical Beat-1 lock bar.

import type { FormBuilder } from "./index.ts";

const PILLAR_COUNT = 16;

const pendulum: FormBuilder = ({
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

  const crimson = vec3(0.95, 0.28, 0.34);
  const cyan = vec3(0.2, 0.84, 0.94);
  const idx = instanceIndex.toFloat();
  const norm = idx.div(PILLAR_COUNT - 1);

  const displace = Fn(() => {
    const wave = sin(
      norm.mul(TWO_PI.mul(3)).sub(U.bars.mul(TWO_PI.div(2)))
    ).mul(mix(float(0.03), float(0.18), U.slice));
    const lift = norm
      .mul(norm)
      .mul(mix(float(0.16), float(0.42), U.open).add(U.hit.mul(0.24)))
      .add(wave);
    const shimmer = cos(
      positionLocal.y.mul(10).add(U.time.mul(2.2)).add(norm.mul(TWO_PI))
    )
      .mul(U.chaos)
      .mul(0.035);
    return vec3(
      shimmer,
      lift.mul(positionLocal.y.add(0.5)),
      sin(norm.mul(TWO_PI).add(U.formant.mul(TWO_PI))).mul(0.04)
    );
  })();

  const pos = deform(positionLocal.add(displace));
  const mat = glassMaterial({
    color: 0xf6_ec_ec,
    flatShading: true,
    roughness: 0.14,
  });
  mat.positionNode = pos;
  mat.iridescenceThicknessNode = filmThickness(220, 740);
  const seam = printIn(mat, solid);
  const tint = mix(crimson, cyan, norm.mul(norm));
  mat.emissiveNode = tint
    .mul(abs(displace.y).mul(1.9).add(0.08))
    .add(accent.mul(seam.mul(1.5)))
    .add(crimson.mul(U.hit.mul(0.45)));

  const pillarGeo = new THREE.BoxGeometry(0.056, 0.78, 0.28, 2, 12, 4);
  const pillars = new THREE.InstancedMesh(pillarGeo, mat, PILLAR_COUNT);
  const wire = new THREE.InstancedMesh(
    new THREE.BoxGeometry(0.056, 0.78, 0.28, 1, 5, 2),
    wireMaterial(crimson, wireOpacity),
    PILLAR_COUNT
  );
  wire.material.positionNode = pos;

  // Compress horizontal spacing geometrically (ballistic acceleration toward Beat 1 on the right)
  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const s = new THREE.Vector3();
  const v = new THREE.Vector3();
  for (let i = 0; i < PILLAR_COUNT; i += 1) {
    const t = i / (PILLAR_COUNT - 1);
    const compressed = 1 - (1 - t) ** 1.85;
    const x = (compressed - 0.5) * 1.92;
    const h = 0.28 + 0.78 * t ** 1.35;
    v.set(x, -0.34 + h * 0.36, (i % 2) * 0.03 - 0.015);
    s.set(0.75 + 0.35 * (1 - t), h, 0.65 + 0.45 * t);
    m.compose(v, q, s);
    pillars.setMatrixAt(i, m);
  }
  wire.instanceMatrix = pillars.instanceMatrix;

  // Cyan 30 Hz fusion horizon bar bisecting the pillars
  const horizonMat = new THREE.MeshStandardNodeMaterial({
    color: 0x0e_14_18,
    metalness: 0.45,
    roughness: 0.18,
  });
  horizonMat.emissiveNode = cyan.mul(
    float(0.65).add(U.hit.mul(0.65)).add(printIn(horizonMat, solid))
  );
  const horizonBar = new THREE.Mesh(
    new THREE.BoxGeometry(2.14, 0.028, 0.36),
    horizonMat
  );
  horizonBar.position.y = 0.04;

  // Monolithic Beat-1 boundary bar on the right edge
  const lockMat = new THREE.MeshStandardNodeMaterial({
    color: 0x16_10_12,
    metalness: 0.6,
    roughness: 0.16,
  });
  lockMat.emissiveNode = accent.mul(
    float(0.8).add(U.hit.mul(0.95)).add(printIn(lockMat, solid))
  );
  const lockBar = new THREE.Mesh(
    new THREE.BoxGeometry(0.068, 1.18, 0.36),
    lockMat
  );
  lockBar.position.set(1.04, 0.05, 0);

  group.add(pillars, wire, horizonBar, lockBar);
  group.rotation.x = 0.16;

  return (dt, moving) => {
    if (moving) {
      group.rotation.y += dt * 0.12;
    }
  };
};

export default pendulum;
