// Remanence: twin counter-rotating magnetic tape spools bridged by a glowing oxide ribbon
// and four harmonic playback heads pulsing across the dub echo timeline.

import type { FormBuilder } from "./index.ts";

const SPOOLS = 2;

const spools: FormBuilder = ({
  THREE,
  TSL,
  U,
  group,
  solid,
  wireOpacity,
  accent,
  helpers,
}) => {
  const { Fn, float, vec3, sin, cos, instanceIndex, positionLocal, TWO_PI } =
    TSL;
  const { deform, printIn, filmThickness, glassMaterial, wireMaterial } =
    helpers;

  const ochre = vec3(0.88, 0.68, 0.28);
  const idx = instanceIndex.toFloat();
  const phase = idx.mul(Math.PI);

  const wobble = Fn(() => {
    const drift = sin(U.bars.mul(TWO_PI.div(4)).add(phase))
      .mul(U.chaos)
      .mul(0.06);
    const flux = cos(positionLocal.x.mul(8).add(U.time.mul(1.4)))
      .mul(U.open)
      .mul(0.03);
    return vec3(drift, flux, U.hit.mul(0.08));
  })();

  const pos = deform(positionLocal.add(wobble));
  const mat = glassMaterial({
    color: 0xf4_e6_c8,
    flatShading: true,
    roughness: 0.16,
  });
  mat.positionNode = pos;
  mat.iridescenceThicknessNode = filmThickness(240, 760);
  const seam = printIn(mat, solid);
  mat.emissiveNode = ochre
    .mul(float(0.18).add(U.hit.mul(0.5)))
    .add(accent.mul(seam.mul(1.5)));

  const spoolGeo = new THREE.TorusGeometry(0.46, 0.12, 16, 48);
  const mesh = new THREE.InstancedMesh(spoolGeo, mat, SPOOLS);
  const wire = new THREE.InstancedMesh(
    new THREE.TorusGeometry(0.46, 0.12, 8, 24),
    wireMaterial(ochre, wireOpacity),
    SPOOLS
  );
  wire.material.positionNode = pos;

  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const s = new THREE.Vector3(1, 1, 1);
  const v = new THREE.Vector3();
  for (let i = 0; i < SPOOLS; i += 1) {
    v.set(i === 0 ? -0.58 : 0.58, 0.14, 0);
    m.compose(v, q, s);
    mesh.setMatrixAt(i, m);
  }
  wire.instanceMatrix = mesh.instanceMatrix;

  const ribbonMat = new THREE.MeshStandardNodeMaterial({
    color: 0x16_12_0d,
    metalness: 0.5,
    roughness: 0.25,
  });
  ribbonMat.emissiveNode = accent.mul(
    float(0.75).add(U.hit.mul(0.9)).add(printIn(ribbonMat, solid))
  );
  const ribbon = new THREE.Mesh(
    new THREE.BoxGeometry(1.52, 0.055, 0.08),
    ribbonMat
  );
  ribbon.position.set(0, -0.42, 0);

  group.add(mesh, wire, ribbon);
  group.rotation.x = 0.14;

  return (dt, moving) => {
    if (moving) {
      group.rotation.y += dt * 0.14;
    }
  };
};

export default spools;
