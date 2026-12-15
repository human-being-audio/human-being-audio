// Phase Weld: a cross-track acoustic force field drawn as light. Two phase-locked poles sit on the
// central axis while twenty-four Bark field lines part symmetrically into stereo wings around the
// corridor. Open widens the parting halo, Formant shifts the focus waist, Chaos stirs magnetic
// shimmer, and a hit locks the equatorial 0° phase ring in emerald fire.

import type { FormBuilder } from "./index.ts";

const dipole: FormBuilder = ({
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
    fract,
    sin,
    cos,
    abs,
    exp,
    pow,
    cross,
    normalize,
    instanceIndex,
    positionLocal,
    positionGeometry,
    PI,
  } = TSL;
  const { deform, printIn, filmThickness, glassMaterial, wireMaterial } =
    helpers;
  const LINES = 24;
  const H = 1.02;
  const emerald = vec3(0.14, 0.94, 0.56);
  const gold = vec3(1, 0.78, 0.28);

  // Twenty-four Bark field arcs curving from south pole (-H) to north pole (+H), parting around
  // the central corridor as Open rises and breathing with the bar clock.
  const fieldArc = (radius: number) =>
    Fn(() => {
      const i = instanceIndex.toFloat();
      const phi = i.div(LINES).mul(PI.mul(2));
      const t = positionGeometry.y.add(0.5);
      const y = mix(float(-H), float(H), t);
      const waist = mix(float(-0.35), float(0.35), U.formant);
      const focus = exp(pow(y.sub(waist).mul(1.85), float(2)).negate());
      const spread = mix(float(0.46), float(1.08), U.open).add(U.hit.mul(0.24));
      const ripple = sin(
        t
          .mul(PI.mul(4))
          .sub(U.bars.mul(PI.mul(2)))
          .add(phi.mul(2))
      )
        .mul(0.055)
        .mul(U.chaos);
      const env = sin(PI.mul(t));
      const rArc = env.mul(
        spread.mul(float(0.62).add(focus.mul(0.55))).add(ripple)
      );

      // Analytic derivative wrt t for clean Frenet tube cross-sections.
      const drdt = cos(PI.mul(t))
        .mul(PI)
        .mul(spread.mul(float(0.62).add(focus.mul(0.55))));
      const cPhi = cos(phi);
      const sPhi = sin(phi);
      const centre = vec3(cPhi.mul(rArc), y, sPhi.mul(rArc));
      const tangent = normalize(
        vec3(cPhi.mul(drdt), float(2 * H), sPhi.mul(drdt))
      );
      const radial = vec3(cPhi, float(0), sPhi);
      const binorm = normalize(cross(tangent, radial));
      const norm = cross(binorm, tangent);
      const r = float(radius).mul(
        float(0.85).add(focus.mul(0.45)).add(U.hit.mul(0.9))
      );
      return deform(
        centre
          .add(norm.mul(positionGeometry.x.mul(r)))
          .add(binorm.mul(positionGeometry.z.mul(r)))
      );
    })();

  const lineMat = new THREE.MeshStandardNodeMaterial({
    color: 0x10_1c_18,
    flatShading: true,
    metalness: 0.65,
    roughness: 0.28,
  });
  lineMat.positionNode = fieldArc(0.014);
  const seam = printIn(lineMat, solid);
  const t = positionGeometry.y.add(0.5);
  const idx = instanceIndex.toFloat();
  const pulse = pow(
    fract(t.sub(U.time.mul(0.28)).add(idx.mul(0.19))),
    float(9)
  );
  const midBand = sin(PI.mul(t));
  lineMat.emissiveNode = mix(emerald, gold, pow(midBand, float(1.8)).mul(0.55))
    .mul(float(0.18).add(pulse.mul(1.35)).add(U.hit.mul(0.65)))
    .add(accent.mul(seam.mul(1.6)));
  const lines = new THREE.InstancedMesh(
    new THREE.CylinderGeometry(1, 1, 1, 8, 128, true),
    lineMat,
    LINES
  );
  const linesWire = new THREE.InstancedMesh(
    new THREE.CylinderGeometry(1, 1, 1, 3, 28, true),
    wireMaterial(emerald, wireOpacity),
    LINES
  );
  linesWire.material.positionNode = fieldArc(0.028);

  // Twin phase-locked Key & Main cores sitting at the dipole axis, pulsing in 0° lock.
  const poleMat = glassMaterial({ roughness: 0.1 });
  poleMat.iridescenceThicknessNode = filmThickness(240, 740);
  poleMat.positionNode = deform(positionLocal);
  poleMat.emissiveNode = mix(emerald, gold, abs(positionGeometry.y).mul(1.6))
    .mul(float(0.28).add(U.hit.mul(0.9)))
    .add(accent.mul(printIn(poleMat, solid).mul(1.6)));
  const poles = [-H * 0.64, H * 0.64].map((y) => {
    const core = new THREE.Mesh(
      new THREE.IcosahedronGeometry(0.17, 4),
      poleMat
    );
    core.position.y = y;
    const wire = new THREE.Mesh(
      new THREE.IcosahedronGeometry(0.2, 1),
      wireMaterial(gold, wireOpacity)
    );
    wire.material.positionNode = deform(positionLocal);
    core.add(wire);
    return core;
  });

  // Equatorial 0° Sub Phase-Lock ring orbiting the corridor waist.
  const ringMat = new THREE.MeshStandardNodeMaterial({
    color: 0x0b_14_11,
    metalness: 0.7,
    roughness: 0.25,
  });
  ringMat.positionNode = deform(positionLocal);
  ringMat.emissiveNode = emerald
    .mul(float(0.45).add(U.hit.mul(1.1)))
    .add(accent.mul(printIn(ringMat, solid).mul(1.6)));
  const ring = new THREE.Mesh(
    new THREE.TorusGeometry(0.74, 0.015, 16, 192),
    ringMat
  );
  ring.rotation.x = Math.PI / 2;

  for (const m of [lines, linesWire]) {
    m.frustumCulled = false;
  }
  const field = new THREE.Group();
  field.add(lines, linesWire, ...poles, ring);
  group.add(field);
  group.rotation.set(0.22, -0.3, 0.08);

  return (dt, moving) => {
    if (moving) {
      field.rotation.y += dt * 0.18;
    }
    const s = 0.76 + 0.42 * U.open.value + 0.18 * U.hit.value;
    ring.scale.set(s, s, 1);
    ring.position.y = (U.formant.value - 0.5) * 0.55;
  };
};

export default dipole;
