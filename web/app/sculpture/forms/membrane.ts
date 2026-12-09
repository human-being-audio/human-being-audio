// Strike Body: a tensioned drumhead over its shell, its Chladni standing waves rippling outwards.
// Formant sets the radial wavenumber, Slice the nodal diameters, Open the depth; a hit sends a
// shock ring across the head.

import type { Node } from "three/webgpu";

import type { FormBuilder } from "./index.ts";

const membrane: FormBuilder = ({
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
    smoothstep,
    floor,
    sin,
    cos,
    abs,
    atan,
    positionLocal,
    positionGeometry,
  } = TSL;
  const {
    deform,
    displace,
    printIn,
    filmThickness,
    glassMaterial,
    wireMaterial,
  } = helpers;
  const amber = vec3(1, 0.42, 0.16);
  const cyan = vec3(0.11, 0.91, 1);
  const R = 1.2;
  const chladniAt = Fn(([p]: [Node<"vec3">]) => {
    const r = TSL.length(p.xz);
    const a = atan(p.z, p.x);
    const kr = mix(float(5.5), float(13.5), U.formant);
    const m = floor(mix(float(2), float(6), U.slice));
    const wave = cos(r.mul(kr).sub(U.time.mul(1.8))).mul(
      cos(a.mul(m).add(U.time.mul(0.35)))
    );
    const shock = sin(r.mul(14).sub(U.hit.mul(10)))
      .mul(U.hit)
      .mul(0.24);
    const rimFade = float(1)
      .sub(smoothstep(R * 0.7, R, r))
      .mul(smoothstep(0, 0.12, r).mul(0.6).add(0.4));
    return wave
      .mul(mix(float(0.05), float(0.17), U.open))
      .add(shock)
      .mul(rimFade);
  });
  const chladni = chladniAt(positionGeometry);
  // A disc subdivided in rings as well as spokes, so the standing waves have vertices to move.
  const headGeo = new THREE.RingGeometry(0, R, 128, 40).rotateX(-Math.PI / 2);
  const { position, shaded } = displace((p) => vec3(0, chladniAt(p), 0));
  const headMat = glassMaterial({
    roughness: 0.16,
    side: THREE.DoubleSide,
  });
  headMat.positionNode = shaded;
  headMat.iridescenceThicknessNode = filmThickness(220, 840);
  const seam = printIn(headMat, solid);
  headMat.emissiveNode = amber
    .mul(abs(chladni).mul(2.6))
    .add(accent.mul(seam.mul(1.6)))
    .add(cyan.mul(U.hit.mul(0.5)));
  const head = new THREE.Mesh(headGeo, headMat);
  const headWire = new THREE.Mesh(
    new THREE.RingGeometry(0, R, 48, 12).rotateX(-Math.PI / 2),
    wireMaterial(amber, wireOpacity)
  );
  headWire.material.positionNode = position;

  const shellMat = glassMaterial({
    color: 0xc8_cb_e0,
    roughness: 0.22,
    side: THREE.DoubleSide,
  });
  shellMat.positionNode = deform(positionLocal);
  shellMat.emissiveNode = accent.mul(printIn(shellMat, solid).mul(1.6));
  const shell = new THREE.Mesh(
    new THREE.CylinderGeometry(R, R * 0.94, 0.44, 192, 8, true).translate(
      0,
      -0.24,
      0
    ),
    shellMat
  );

  const hoops = [
    { col: amber, r: R + 0.04, tube: 0.034, y: 0.01 },
    { col: amber, r: R * 0.95, tube: 0.026, y: -0.46 },
  ].map(({ r, tube, col, y }) => {
    const mat = new THREE.MeshStandardNodeMaterial({
      color: 0x0a_0d_14,
      metalness: 0.5,
      roughness: 0.28,
    });
    mat.emissiveNode = col
      .mul(float(0.6).add(U.hit.mul(0.8)))
      .add(accent.mul(printIn(mat, solid)));
    const hoop = new THREE.Mesh(new THREE.TorusGeometry(r, tube, 12, 256), mat);
    hoop.rotation.x = Math.PI * 0.5;
    hoop.position.y = y;
    return hoop;
  });
  group.add(head, headWire, shell, ...hoops);
  group.position.y = 0.1;
  group.rotation.x = 0.95;
  return (dt, moving) => {
    if (moving) {
      group.rotation.y += dt * 0.12;
    }
  };
};

export default membrane;
