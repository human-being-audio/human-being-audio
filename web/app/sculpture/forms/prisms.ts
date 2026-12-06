// Tract Form: a cluster of cut crystals around a core, each glinting in turn, with a spectral fan
// of light through them. Open spreads the cluster; Slice brightens the fan.

import type { FormBuilder } from "./index.ts";

const prisms: FormBuilder = ({
  THREE,
  TSL,
  U,
  stage,
  group,
  solid,
  wireOpacity,
  accent,
  helpers,
}) => {
  const {
    float,
    vec3,
    sin,
    pow,
    dot,
    hash,
    instanceIndex,
    positionLocal,
    positionGeometry,
    normalView,
    positionViewDirection,
  } = TSL;
  const {
    spectrum,
    fresnel,
    seedInt,
    deform,
    printIn,
    filmThickness,
    wireMaterial,
  } = helpers;
  let seedState = 7;
  const rand = (): number => {
    seedState = (seedState * 16_807) % 2_147_483_647;
    return seedState / 2_147_483_647;
  };
  const base = [
    { p: new THREE.Vector3(0, 0, 0), r: new THREE.Euler(0.2, 0.4, 0), s: 0.62 },
  ];
  for (let i = 0; i < 13; i += 1) {
    const ang = (i / 13) * Math.PI * 2 + rand() * 0.4;
    const y = (rand() - 0.5) * 1.4;
    const R = 0.78 + rand() * 0.34;
    base.push({
      p: new THREE.Vector3(Math.cos(ang) * R, y, Math.sin(ang) * R),
      r: new THREE.Euler(rand() * 3, rand() * 3, rand() * 3),
      s: 0.12 + rand() * 0.2,
    });
  }
  const geo = new THREE.OctahedronGeometry(1, 0);
  const mat = new THREE.MeshPhysicalNodeMaterial({
    clearcoat: 1,
    clearcoatRoughness: 0.02,
    color: 0x1b_1a_26,
    flatShading: true,
    ior: 2.3,
    iridescence: 1,
    iridescenceIOR: 2,
    metalness: 0,
    roughness: 0.03,
    specularIntensity: 1,
  });
  const ii = instanceIndex.toFloat();
  const glint = pow(
    sin(
      U.time
        .mul(float(0.7).add(hash(ii.add(seedInt)).mul(0.35)))
        .add(ii.mul(2.4))
    )
      .mul(0.5)
      .add(0.5),
    6
  );
  mat.positionNode = deform(positionLocal);
  mat.iridescenceThicknessNode = filmThickness(200, 900);
  const seam = printIn(mat, solid);
  mat.emissiveNode = spectrum(
    dot(normalView, positionViewDirection)
      .mul(1.6)
      .add(U.formant)
      .add(U.time.mul(0.03))
  )
    .mul(fresnel().mul(0.45))
    .add(accent.mul(glint.mul(0.55).add(seam.mul(1.6)).add(U.hit.mul(0.5))));
  const mesh = new THREE.InstancedMesh(geo, mat, base.length);
  const wire = new THREE.InstancedMesh(
    geo,
    wireMaterial(accent, wireOpacity),
    base.length
  );
  wire.material.positionNode = deform(positionLocal);
  wire.instanceMatrix = mesh.instanceMatrix;

  const RAYS = 13;
  const rayMat = new THREE.MeshStandardNodeMaterial({
    color: 0x00_00_00,
    depthWrite: false,
    transparent: true,
  });
  const ri = instanceIndex.toFloat();
  const shimmer = sin(U.time.mul(0.8).add(ri.mul(0.9)))
    .mul(0.2)
    .add(0.8);
  const along = float(1).sub(positionGeometry.z.add(0.5).mul(0.5).add(0.25));
  rayMat.colorNode = vec3(0);
  rayMat.emissiveNode = spectrum(ri.div(RAYS).mul(0.85)).mul(shimmer).mul(0.9);
  rayMat.opacityNode = solid.mul(along).mul(float(0.25).add(U.slice.mul(0.45)));
  rayMat.positionNode = deform(positionLocal);
  const rays = new THREE.InstancedMesh(
    new THREE.CylinderGeometry(0.5, 0.5, 1, 8, 1)
      .rotateX(Math.PI / 2)
      .translate(0, 0, 0.5),
    rayMat,
    RAYS
  );
  const rm = new THREE.Matrix4();
  const rq = new THREE.Quaternion();
  for (let i = 0; i < RAYS; i += 1) {
    rq.setFromEuler(new THREE.Euler(-0.55 + i * 0.092, 1.15, 0));
    rm.compose(
      new THREE.Vector3(0.2, 0, 0),
      rq,
      new THREE.Vector3(0.012, 0.012, 3)
    );
    rays.setMatrixAt(i, rm);
  }
  group.add(mesh, wire, rays);
  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const sv = new THREE.Vector3();
  const pv = new THREE.Vector3();
  const e = new THREE.Euler();
  let t = 0;
  return (dt, moving) => {
    if (moving) {
      t += dt;
    }
    const spread = 0.85 + stage.macros.open * 0.5 + U.hit.value * 0.3;
    for (const [i, b] of base.entries()) {
      pv.copy(b.p).multiplyScalar(spread);
      pv.y += Math.sin(t * 0.7 + i) * 0.04;
      e.set(b.r.x + t * 0.12 * ((i % 3) - 1), b.r.y + t * 0.16, b.r.z);
      q.setFromEuler(e);
      sv.setScalar(b.s);
      m.compose(pv, q, sv);
      mesh.setMatrixAt(i, m);
    }
    mesh.instanceMatrix.needsUpdate = true;
    if (moving) {
      group.rotation.y += dt * 0.08;
    }
  };
};

export default prisms;
