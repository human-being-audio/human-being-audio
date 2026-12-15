// Delaunay: twenty-four crystalline Voronoi facet prisms tessellating a floating glacial mosaic plane,
// encircled by a luminous orbital ring whose elevation ripples smoothly as acoustic grains bloom.

import type { FormBuilder } from "./index.ts";

const CELL_COUNT = 24;

const voronoi: FormBuilder = ({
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

  const teal = vec3(0.16, 0.86, 0.82);
  const ice = vec3(0.68, 0.95, 0.98);
  const idx = instanceIndex.toFloat();
  const norm = idx.div(CELL_COUNT - 1);

  const displace = Fn(() => {
    const orbit = sin(
      norm.mul(TWO_PI.mul(2)).add(U.bars.mul(TWO_PI.div(4)))
    ).mul(mix(float(0.08), float(0.28), U.open));
    const grainLift = cos(
      norm.mul(TWO_PI.mul(3)).sub(U.time.mul(1.6)).add(U.formant.mul(TWO_PI))
    )
      .mul(mix(float(0.05), float(0.18), U.slice))
      .add(U.hit.mul(0.16));
    const shimmer = sin(positionLocal.x.mul(9).add(U.time.mul(2.1)))
      .mul(U.chaos)
      .mul(0.025);
    return vec3(shimmer, orbit.add(grainLift), shimmer.mul(-0.6));
  })();

  const pos = deform(positionLocal.add(displace));
  const mat = glassMaterial({
    color: 0xd8_f6_f4,
    flatShading: true,
    roughness: 0.12,
  });
  mat.positionNode = pos;
  mat.iridescenceThicknessNode = filmThickness(280, 740);
  const seam = printIn(mat, solid);
  const glowTint = mix(teal, ice, norm);
  mat.emissiveNode = glowTint
    .mul(abs(displace.y).mul(1.6).add(0.08))
    .add(accent.mul(seam.mul(1.5)))
    .add(ice.mul(U.hit.mul(0.4)));

  const cellGeo = new THREE.CylinderGeometry(0.15, 0.17, 0.22, 6, 1);
  const cells = new THREE.InstancedMesh(cellGeo, mat, CELL_COUNT);
  const wire = new THREE.InstancedMesh(
    new THREE.CylinderGeometry(0.15, 0.17, 0.22, 6, 1),
    wireMaterial(teal, wireOpacity),
    CELL_COUNT
  );
  wire.material.positionNode = pos;

  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const euler = new THREE.Euler();
  const s = new THREE.Vector3();
  const v = new THREE.Vector3();
  const golden = Math.PI * (3 - Math.sqrt(5));
  for (let i = 0; i < CELL_COUNT; i += 1) {
    const r = 0.22 + 0.72 * Math.sqrt((i + 0.5) / CELL_COUNT);
    const theta = i * golden;
    const x = Math.cos(theta) * r;
    const z = Math.sin(theta) * r * 0.86;
    const scaleH = 0.55 + 0.95 * (1 - r * 0.55);
    v.set(x, -0.06 + (scaleH - 0.8) * 0.12, z);
    euler.set(0, theta * 0.5, 0);
    q.setFromEuler(euler);
    s.set(
      0.85 + 0.28 * (i % 3) * 0.4,
      scaleH,
      0.85 + 0.28 * ((i + 1) % 3) * 0.4
    );
    m.compose(v, q, s);
    cells.setMatrixAt(i, m);
  }
  wire.instanceMatrix = cells.instanceMatrix;

  const ringMat = new THREE.MeshStandardNodeMaterial({
    color: 0x10_14_16,
    metalness: 0.6,
    roughness: 0.16,
  });
  ringMat.emissiveNode = accent.mul(
    float(0.65).add(U.hit.mul(0.8)).add(printIn(ringMat, solid))
  );
  const ring = new THREE.Mesh(
    new THREE.TorusGeometry(1.06, 0.018, 10, 192),
    ringMat
  );
  ring.rotation.x = Math.PI * 0.5;
  ring.position.y = 0.14;

  group.add(cells, wire, ring);
};

export default voronoi;
