// Kick Stencil: a phase-locked drive piston, stroking on the beat, ringed by damped zero-crossing shock
// rings that lift with each stroke.

import type { Node } from "three/webgpu";

import type { FormBuilder } from "./index.ts";

const piston: FormBuilder = ({
  THREE,
  TSL,
  U,
  group,
  solid,
  wireOpacity,
  accent,
  helpers,
}) => {
  const { Fn, float, vec3, mix, sin, instanceIndex, positionLocal, TWO_PI } =
    TSL;
  const {
    deform,
    displace,
    printIn,
    filmThickness,
    glassMaterial,
    wireMaterial,
  } = helpers;
  const emerald = vec3(0.24, 0.9, 0.63);
  const cyan = vec3(0.22, 0.91, 1);
  const amber = vec3(0.96, 0.65, 0.22);
  // The stroke is a few hundredths of the body's radius, so the vertex's normal stands for its
  // neighbours' along the finite differences.
  const strokeAt = Fn(([p, n]: [Node<"vec3">, Node<"vec3">]) => {
    const yNorm = p.y.mul(1.5);
    const pulse = sin(U.bars.mul(TWO_PI).sub(yNorm.mul(2.2)))
      .mul(0.06)
      .mul(U.open.add(0.35));
    const slam = U.hit.mul(-0.34);
    const radial = sin(
      yNorm.mul(mix(float(4), float(12), U.formant)).sub(U.time.mul(2.4))
    )
      .mul(0.035)
      .mul(U.slice.add(0.25));
    return vec3(n.x.mul(radial), pulse.add(slam), n.z.mul(radial));
  });
  const { position: corePos, shaded } = displace((p, n) => strokeAt(p, n));
  const coreMat = glassMaterial({ roughness: 0.12 });
  coreMat.positionNode = shaded;
  coreMat.iridescenceThicknessNode = filmThickness(200, 860);
  coreMat.emissiveNode = emerald
    .mul(float(0.08).add(U.hit.mul(0.8)))
    .add(accent.mul(printIn(coreMat, solid).mul(1.6)));
  const core = new THREE.Mesh(
    new THREE.CylinderGeometry(0.48, 0.54, 1.38, 96, 48),
    coreMat
  );
  const coreWire = new THREE.Mesh(
    new THREE.CylinderGeometry(0.48, 0.54, 1.38, 24, 8),
    wireMaterial(emerald, wireOpacity)
  );
  coreWire.material.positionNode = corePos;

  const ringCount = 5;
  const ri = instanceIndex.toFloat();
  const waveY = sin(U.bars.mul(TWO_PI).sub(ri.mul(0.85)))
    .mul(mix(float(0.06), float(0.24), U.open))
    .add(U.hit.mul(0.28).mul(float(1).sub(ri.div(float(ringCount)))));
  const ringMat = new THREE.MeshStandardNodeMaterial({
    color: 0x0a_0d_12,
    metalness: 0.5,
    roughness: 0.26,
  });
  ringMat.positionNode = deform(positionLocal.add(vec3(0, waveY, 0)));
  const ringSeam = printIn(ringMat, solid);
  ringMat.emissiveNode = mix(
    emerald,
    mix(cyan, amber, ri.div(float(ringCount - 1))),
    float(0.55)
  )
    .mul(float(0.6).add(U.hit.mul(0.8)))
    .add(accent.mul(ringSeam));
  const shockRings = new THREE.InstancedMesh(
    new THREE.TorusGeometry(1, 0.026, 12, 256),
    ringMat,
    ringCount
  );
  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion().setFromEuler(
    new THREE.Euler(Math.PI * 0.5, 0, 0)
  );
  const s = new THREE.Vector3();
  const v = new THREE.Vector3();
  for (let j = 0; j < ringCount; j += 1) {
    const r = 0.7 + j * 0.18;
    v.set(0, -0.44 + j * 0.22, 0);
    s.set(r, r, 1);
    m.compose(v, q, s);
    shockRings.setMatrixAt(j, m);
  }
  group.add(core, coreWire, shockRings);
  group.rotation.x = 0.42;
  return (dt, moving) => {
    if (moving) {
      group.rotation.y += dt * 0.13;
    }
  };
};

export default piston;
