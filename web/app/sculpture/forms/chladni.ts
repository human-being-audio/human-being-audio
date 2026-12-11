// Catenary: a suspended incandescent cerise hyperbolic catenary waveguide vibrating above a
// 2D Chladni standing-wave glass plate with ice-teal nodal ripples and an amber bridge ring.

import type { FormBuilder } from "./index.ts";

const PLATE_MODES = 8;

const chladni: FormBuilder = ({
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

  const cerise = vec3(0.96, 0.24, 0.58);
  const teal = vec3(0.18, 0.86, 0.82);
  const amber = vec3(0.98, 0.72, 0.22);

  // 2D Chladni standing-wave nodal plate: cos(m*pi*x)*cos(n*pi*z) - cos(n*pi*x)*cos(m*pi*z)
  const plateDisplace = Fn(() => {
    const px = positionLocal.x.mul(3.2);
    const pz = positionLocal.z.mul(3.2);
    const phase = U.time.mul(1.6).add(U.bars.mul(TWO_PI.div(4)));
    const modeA = cos(px.mul(2).add(U.formant.mul(1.5)))
      .mul(cos(pz.mul(3)))
      .sub(cos(px.mul(3)).mul(cos(pz.mul(2).sub(U.slice.mul(1.5)))));
    const modeB = sin(px.mul(4).add(phase.mul(0.5))).mul(
      sin(pz.mul(3).sub(phase.mul(0.4)))
    );
    const amp = mix(float(0.06), float(0.18), U.open).add(U.hit.mul(0.1));
    const yOff = mix(modeA, modeB, U.chaos).mul(amp);
    return vec3(float(0), yOff, float(0));
  })();

  const platePos = deform(positionLocal.add(plateDisplace));
  const plateMat = glassMaterial({
    color: 0xd4_f8_f6,
    flatShading: true,
    roughness: 0.1,
    side: THREE.DoubleSide,
  });
  plateMat.positionNode = platePos;
  plateMat.iridescenceThicknessNode = filmThickness(220, 780);
  const plateSeam = printIn(plateMat, solid);
  plateMat.emissiveNode = mix(teal, cerise, U.formant)
    .mul(abs(plateDisplace.y).mul(3.6).add(0.12))
    .add(accent.mul(plateSeam.mul(1.6)))
    .add(amber.mul(U.hit.mul(0.38)));

  const plateGeo = new THREE.PlaneGeometry(1.88, 1.88, 36, 36);
  plateGeo.rotateX(-Math.PI * 0.5);
  plateGeo.translate(0, -0.34, 0);
  const plate = new THREE.Mesh(plateGeo, plateMat);

  const plateWireGeo = new THREE.PlaneGeometry(1.9, 1.9, 18, 18);
  plateWireGeo.rotateX(-Math.PI * 0.5);
  plateWireGeo.translate(0, -0.33, 0);
  const plateWire = new THREE.Mesh(
    plateWireGeo,
    wireMaterial(teal, wireOpacity)
  );
  plateWire.material.positionNode = platePos;

  // Suspended incandescent cerise hyperbolic catenary string ribbon above the plate
  const curvePts: InstanceType<typeof THREE.Vector3>[] = [];
  for (let i = 0; i <= 48; i += 1) {
    const u = (i / 48) * 2 - 1;
    const x = u * 1.08;
    const y = 0.52 - 0.54 * (1 - Math.cosh(u * 1.15) / Math.cosh(1.15));
    curvePts.push(new THREE.Vector3(x, y, 0));
  }
  const catCurve = new THREE.CatmullRomCurve3(curvePts);
  const stringGeo = new THREE.TubeGeometry(catCurve, 72, 0.036, 12, false);

  const stringDisplace = Fn(() => {
    const env = float(1).sub(positionLocal.x.mul(positionLocal.x).mul(0.84));
    const vib = sin(
      positionLocal.x.mul(7.5).add(U.time.mul(6.4)).add(U.slice.mul(TWO_PI))
    )
      .mul(mix(float(0.05), float(0.19), U.open).add(U.hit.mul(0.14)))
      .mul(env);
    const lateral = cos(positionLocal.x.mul(5.2).sub(U.time.mul(4.2)))
      .mul(mix(float(0.02), float(0.1), U.chaos))
      .mul(env);
    return vec3(float(0), vib, lateral);
  })();

  const stringMat = new THREE.MeshStandardNodeMaterial({
    color: 0x1a_0c_14,
    metalness: 0.55,
    roughness: 0.14,
  });
  stringMat.positionNode = deform(positionLocal.add(stringDisplace));
  stringMat.emissiveNode = cerise
    .mul(float(0.85).add(U.hit.mul(0.85)).add(printIn(stringMat, solid)))
    .add(amber.mul(U.formant.mul(0.32)));
  const stringMesh = new THREE.Mesh(stringGeo, stringMat);

  // Coupled modal resonator columns rising beneath the catenary arc
  const idx = instanceIndex.toFloat();
  const norm = idx.div(PLATE_MODES - 1);
  const colDisplace = Fn(() => {
    const pulse = sin(
      norm.mul(TWO_PI.mul(2)).add(U.time.mul(2.4)).add(U.bars.mul(TWO_PI))
    )
      .mul(mix(float(0.04), float(0.16), U.slice))
      .add(U.hit.mul(0.12));
    return vec3(float(0), pulse, float(0));
  })();

  const colMat = glassMaterial({
    color: 0xf8_d8_ea,
    flatShading: true,
    roughness: 0.16,
  });
  colMat.positionNode = deform(positionLocal.add(colDisplace));
  colMat.emissiveNode = mix(cerise, teal, norm)
    .mul(float(0.24).add(abs(colDisplace.y).mul(2.2)))
    .add(accent.mul(printIn(colMat, solid).mul(1.1)));

  const colGeo = new THREE.CylinderGeometry(0.028, 0.028, 0.42, 8, 1);
  const columns = new THREE.InstancedMesh(colGeo, colMat, PLATE_MODES);
  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const sc = new THREE.Vector3();
  const tr = new THREE.Vector3();
  for (let i = 0; i < PLATE_MODES; i += 1) {
    const angle = (i / PLATE_MODES) * Math.PI * 2;
    const radius = 0.66;
    const heightScale = 0.65 + 0.55 * Math.abs(Math.cos(angle * 2));
    tr.set(Math.cos(angle) * radius, -0.08, Math.sin(angle) * radius);
    sc.set(1, heightScale, 1);
    m.compose(tr, q, sc);
    columns.setMatrixAt(i, m);
  }

  // Orbiting liquid-amber bridge resonance halo
  const haloMat = new THREE.MeshStandardNodeMaterial({
    color: 0x1a_14_0c,
    metalness: 0.68,
    roughness: 0.14,
  });
  haloMat.emissiveNode = amber.mul(
    float(0.55).add(U.open.mul(0.55)).add(printIn(haloMat, solid))
  );
  const halo = new THREE.Mesh(
    new THREE.TorusGeometry(1.16, 0.014, 10, 192),
    haloMat
  );
  halo.rotation.order = "YXZ";
  halo.rotation.set(Math.PI * 0.46, 0.18, 0);

  group.add(plate, plateWire, stringMesh, columns, halo);

  return (dt, moving) => {
    if (!moving) {
      return;
    }
    halo.rotation.y += dt * 0.42;
    columns.rotation.y -= dt * 0.24;
  };
};

export default chladni;
