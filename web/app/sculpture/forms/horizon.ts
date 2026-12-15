// Peak Mantle: a razor ceiling bar bisecting sixteen dispersed glass waveform ridges, with a
// translucent shaved peak crest hovering above the horizon as peaks press into the ceiling.

import type { FormBuilder } from "./index.ts";

const RIDGE_COUNT = 16;

const horizon: FormBuilder = ({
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
    min,
    instanceIndex,
    positionLocal,
    TWO_PI,
  } = TSL;
  const { deform, printIn, filmThickness, glassMaterial, wireMaterial } =
    helpers;

  const amber = vec3(0.96, 0.78, 0.24);
  const cyan = vec3(0.24, 0.82, 0.94);
  const idx = instanceIndex.toFloat();
  const norm = idx.div(RIDGE_COUNT - 1);
  const arch = sin(norm.mul(Math.PI));

  const displace = Fn(() => {
    const chirp = sin(
      norm.mul(TWO_PI.mul(2)).sub(U.bars.mul(TWO_PI.div(4)))
    ).mul(mix(float(0.06), float(0.22), U.slice));
    const lift = arch
      .mul(mix(float(0.18), float(0.46), U.open).add(U.hit.mul(0.22)))
      .add(chirp);
    const clampedY = min(lift, float(0.44));
    const ripple = cos(
      positionLocal.x.mul(8).add(U.time.mul(1.4)).add(norm.mul(TWO_PI))
    )
      .mul(U.chaos)
      .mul(0.03);
    return vec3(
      ripple,
      clampedY.mul(positionLocal.y.add(0.5)),
      sin(norm.mul(TWO_PI).add(U.formant.mul(TWO_PI))).mul(0.05)
    );
  })();

  const pos = deform(positionLocal.add(displace));
  const mat = glassMaterial({
    color: 0xf6_ec_d4,
    flatShading: true,
    roughness: 0.14,
  });
  mat.positionNode = pos;
  mat.iridescenceThicknessNode = filmThickness(240, 760);
  const seam = printIn(mat, solid);
  const tint = mix(cyan, amber, arch);
  mat.emissiveNode = tint
    .mul(abs(displace.y).mul(1.8).add(0.06))
    .add(accent.mul(seam.mul(1.5)))
    .add(amber.mul(U.hit.mul(0.45)));

  const ridgeGeo = new THREE.BoxGeometry(0.072, 0.72, 0.34, 2, 12, 4);
  const ridges = new THREE.InstancedMesh(ridgeGeo, mat, RIDGE_COUNT);
  const wire = new THREE.InstancedMesh(
    new THREE.BoxGeometry(0.072, 0.72, 0.34, 1, 5, 2),
    wireMaterial(amber, wireOpacity),
    RIDGE_COUNT
  );
  wire.material.positionNode = pos;

  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const s = new THREE.Vector3();
  const v = new THREE.Vector3();
  for (let i = 0; i < RIDGE_COUNT; i += 1) {
    const t = i / (RIDGE_COUNT - 1);
    const x = (t - 0.5) * 1.92;
    const envelope = Math.sin(t * Math.PI);
    const h = 0.38 + 0.62 * envelope;
    v.set(x, -0.22 + (h - 1) * 0.16, (i % 2) * 0.04 - 0.02);
    s.set(1, h, 0.7 + 0.45 * envelope);
    m.compose(v, q, s);
    ridges.setMatrixAt(i, m);
  }
  wire.instanceMatrix = ridges.instanceMatrix;

  const barMat = new THREE.MeshStandardNodeMaterial({
    color: 0x10_11_14,
    metalness: 0.55,
    roughness: 0.18,
  });
  barMat.emissiveNode = accent.mul(
    float(0.75).add(U.hit.mul(0.85)).add(printIn(barMat, solid))
  );
  const bar = new THREE.Mesh(new THREE.BoxGeometry(2.14, 0.044, 0.44), barMat);
  bar.position.y = 0.46;

  const capMat = glassMaterial({
    color: 0xf8_ee_d8,
    opacity: 0.42,
    roughness: 0.08,
    transparent: true,
  });
  capMat.positionNode = deform(positionLocal);
  capMat.opacityNode = solid.mul(0.42);
  capMat.emissiveNode = cyan.mul(float(0.28).add(U.hit.mul(0.55)));
  const cap = new THREE.Mesh(new THREE.ConeGeometry(0.38, 0.24, 4), capMat);
  cap.position.y = 0.68;
  cap.rotation.y = Math.PI * 0.25;

  group.add(ridges, wire, bar, cap);
  group.rotation.x = 0.18;

  return (dt, moving) => {
    if (moving) {
      group.rotation.y += dt * 0.11;
    }
  };
};

export default horizon;
