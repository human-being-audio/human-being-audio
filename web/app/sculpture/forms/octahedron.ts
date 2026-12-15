// Nitride: a luminous faceted octahedral crystal prism suspended inside dual counter-rotating
// refractive filter rings, splitting electric amethyst, glacial cyan, and opal gold light.

import type { FormBuilder } from "./index.ts";

const FACET_SLICES = 10;

const octahedron: FormBuilder = ({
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

  const amethyst = vec3(0.68, 0.42, 0.98);
  const cyan = vec3(0.32, 0.84, 0.96);
  const gold = vec3(0.96, 0.72, 0.34);

  // Central octahedral prism whose facets breathe with Wavetable Pos, Warp, and Thru-Zero FM
  const crystalDisplace = Fn(() => {
    const wave = sin(
      positionLocal.y.mul(5.5).add(U.time.mul(1.8)).add(U.formant.mul(TWO_PI))
    ).mul(mix(float(0.03), float(0.14), U.open));
    const fmRipple = cos(
      positionLocal.x
        .mul(7)
        .sub(positionLocal.z.mul(6))
        .add(U.bars.mul(TWO_PI.div(2)))
    )
      .mul(U.chaos)
      .mul(0.06);
    const pulse = U.hit.mul(0.08);
    return vec3(
      wave.add(fmRipple),
      wave.mul(0.6).add(pulse),
      fmRipple.mul(-0.8)
    );
  })();

  const crystalPos = deform(positionLocal.add(crystalDisplace));
  const crystalMat = glassMaterial({
    color: 0xe6_dc_ff,
    flatShading: true,
    roughness: 0.08,
  });
  crystalMat.positionNode = crystalPos;
  crystalMat.iridescenceThicknessNode = filmThickness(240, 820);
  const seam = printIn(crystalMat, solid);
  crystalMat.emissiveNode = mix(amethyst, cyan, U.slice)
    .mul(abs(crystalDisplace.x).mul(2.2).add(0.12))
    .add(accent.mul(seam.mul(1.7)))
    .add(gold.mul(U.hit.mul(0.45)));

  const coreGeo = new THREE.OctahedronGeometry(0.76, 0);
  coreGeo.scale(0.86, 1.24, 0.86);
  const core = new THREE.Mesh(coreGeo, crystalMat);

  const coreWireGeo = new THREE.OctahedronGeometry(0.77, 0);
  coreWireGeo.scale(0.86, 1.24, 0.86);
  const coreWire = new THREE.Mesh(
    coreWireGeo,
    wireMaterial(amethyst, wireOpacity)
  );
  coreWire.material.positionNode = crystalPos;

  // Stacked wavetable crystal refraction plates orbiting the equatorial plane
  const idx = instanceIndex.toFloat();
  const norm = idx.div(FACET_SLICES - 1);
  const sliceDisplace = Fn(() => {
    const scan = sin(norm.mul(TWO_PI).add(U.bars.mul(TWO_PI.div(4)))).mul(
      mix(float(0.04), float(0.16), U.slice)
    );
    const lift = cos(norm.mul(TWO_PI.mul(2)).sub(U.time.mul(1.4)))
      .mul(mix(float(0.02), float(0.09), U.open))
      .add(U.hit.mul(0.09));
    return vec3(scan.mul(0.35), lift, scan.mul(-0.35));
  })();

  const slicePos = deform(positionLocal.add(sliceDisplace));
  const sliceMat = glassMaterial({
    color: 0xd8_f0_ff,
    flatShading: true,
    roughness: 0.14,
  });
  sliceMat.positionNode = slicePos;
  sliceMat.iridescenceThicknessNode = filmThickness(300, 700);
  const sliceSeam = printIn(sliceMat, solid);
  sliceMat.emissiveNode = mix(amethyst, cyan, norm)
    .mul(float(0.16).add(abs(sliceDisplace.y).mul(1.8)))
    .add(accent.mul(sliceSeam.mul(1.2)));

  const sliceGeo = new THREE.CylinderGeometry(0.96, 0.96, 0.018, 4, 1);
  const slices = new THREE.InstancedMesh(sliceGeo, sliceMat, FACET_SLICES);
  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const euler = new THREE.Euler();
  const sc = new THREE.Vector3();
  const tr = new THREE.Vector3();
  for (let i = 0; i < FACET_SLICES; i += 1) {
    const t = i / (FACET_SLICES - 1) - 0.5;
    const rad = 1 - Math.abs(t) * 0.74;
    tr.set(0, t * 1.18, 0);
    euler.set(0, Math.PI * 0.25 + t * 0.35, 0);
    q.setFromEuler(euler);
    sc.set(rad, 1, rad);
    m.compose(tr, q, sc);
    slices.setMatrixAt(i, m);
  }

  // Dual refractive filter orbit rings (Filter 1 Amethyst + Filter 2 Cyan)
  const ring1Mat = new THREE.MeshStandardNodeMaterial({
    color: 0x12_10_1a,
    metalness: 0.65,
    roughness: 0.14,
  });
  ring1Mat.emissiveNode = amethyst.mul(
    float(0.65).add(U.hit.mul(0.75)).add(printIn(ring1Mat, solid))
  );
  const ring1 = new THREE.Mesh(
    new THREE.TorusGeometry(1.12, 0.016, 10, 192),
    ring1Mat
  );
  ring1.rotation.set(Math.PI * 0.42, 0.22, 0);

  const ring2Mat = new THREE.MeshStandardNodeMaterial({
    color: 0x10_16_1a,
    metalness: 0.65,
    roughness: 0.14,
  });
  ring2Mat.emissiveNode = cyan.mul(
    float(0.6).add(U.open.mul(0.55)).add(printIn(ring2Mat, solid))
  );
  const ring2 = new THREE.Mesh(
    new THREE.TorusGeometry(1.04, 0.014, 10, 192),
    ring2Mat
  );
  ring2.rotation.set(Math.PI * 0.58, -0.26, 0.18);

  group.add(core, coreWire, slices, ring1, ring2);

  return (dt, moving) => {
    if (!moving) {
      return;
    }
    ring1.rotation.z += dt * 0.48;
    ring2.rotation.z -= dt * 0.48 * 0.78;
  };
};

export default octahedron;
