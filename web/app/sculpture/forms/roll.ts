import type { FormBuilder } from "./index.ts";

// Four voices share a sixteen-step cylinder. Each step passes the same playhead.
const roll: FormBuilder = ({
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
    smoothstep,
    floor,
    fract,
    sin,
    cos,
    hash,
    rotate,
    instanceIndex,
    positionLocal,
    TWO_PI,
  } = TSL;
  const { deform, printIn, filmThickness, glassMaterial, wireMaterial } =
    helpers;
  const steps = 16;
  const voices = 4;
  const count = steps * voices;
  const step = floor(instanceIndex.toFloat().div(voices));
  const offset = step.div(steps);
  const phase = fract(U.bars.sub(offset));
  const lit = float(1).sub(
    smoothstep(0, mix(float(0.06), float(0.32), U.slice), phase)
  );
  const position = Fn(() => {
    const angle = offset.mul(TWO_PI);
    const radial = vec3(cos(angle), 0, sin(angle));
    const spread = U.open.mul(0.28).add(lit.mul(0.18)).add(U.hit.mul(0.07));
    const flutter = hash(instanceIndex.toFloat())
      .sub(0.5)
      .mul(U.chaos)
      .mul(0.38);
    const p = positionLocal.add(radial.mul(spread.add(flutter)));
    return deform(rotate(p, vec3(0, U.bars.mul(TWO_PI), 0)));
  })();
  const mat = glassMaterial({ roughness: 0.15 });
  mat.positionNode = position;
  mat.iridescenceThicknessNode = filmThickness(220, 820);
  const seam = printIn(mat, solid);
  mat.emissiveNode = accent.mul(
    lit.mul(0.72).add(seam.mul(1.6)).add(U.hit.mul(0.15))
  );
  const mesh = new THREE.InstancedMesh(
    new addons.RoundedBoxGeometry(1, 1, 1, 2, 0.17),
    mat,
    count
  );
  const wire = new THREE.InstancedMesh(
    new THREE.BoxGeometry(1, 1, 1),
    wireMaterial(accent, wireOpacity),
    count
  );
  wire.material.positionNode = position;
  const matrix = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const axis = new THREE.Vector3(0, 1, 0);
  const v = new THREE.Vector3();
  const size = new THREE.Vector3();
  const motif = [0, 2, 3, 2, 0, 4, 3, 1, 0, 2, 3, 4, 2, 3, 1, 0];
  for (let beat = 0; beat < steps; beat += 1) {
    const angle = (beat * Math.PI * 2) / steps;
    q.setFromAxisAngle(axis, -angle);
    for (let part = 0; part < voices; part += 1) {
      const pitch = motif[(beat + part * 3) % steps] ?? 0;
      const height = (part - 1.5) * 0.48 + (pitch - 2) * 0.073;
      v.set(Math.cos(angle) * 0.97, height, Math.sin(angle) * 0.97);
      size.set(0.25, 0.132, (beat + part) % 3 === 0 ? 0.17 : 0.31);
      matrix.compose(v, q, size);
      mesh.setMatrixAt(beat * voices + part, matrix);
    }
  }
  wire.instanceMatrix = mesh.instanceMatrix;
  group.add(mesh, wire);
  group.rotation.x = 0.36;
  group.rotation.z = -0.24;
};

export default roll;
