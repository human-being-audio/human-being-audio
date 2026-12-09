// Ligature: a voice-led trefoil carrying key A to key B, with a bright bridge travelling the strand,
// ringed by its four section orbits.

import type { Node } from "three/webgpu";

import type { FormBuilder } from "./index.ts";

const knot: FormBuilder = ({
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
    pow,
    atan,
    instanceIndex,
    positionLocal,
    positionGeometry,
    PI,
    TWO_PI,
  } = TSL;
  const {
    deform,
    displace,
    printIn,
    filmThickness,
    glassMaterial,
    wireMaterial,
  } = helpers;
  const violet = vec3(0.66, 0.52, 1);
  const cyan = vec3(0.22, 0.91, 1);
  const amber = vec3(0.96, 0.65, 0.22);
  // Angle around the knot's centre; whole-number multiples keep the wave seamless where atan wraps.
  const along = atan(positionGeometry.y, positionGeometry.x);
  const weaveAt = Fn(([p]: [Node<"vec3">]) => {
    const around = atan(p.y, p.x);
    const lobes = floor(mix(float(3), float(9.99), U.formant));
    const swell = sin(around.mul(lobes).sub(U.bars.mul(TWO_PI)))
      .mul(0.016)
      .mul(U.open.add(0.35));
    const ripple = sin(
      around
        .mul(floor(mix(float(12), float(36.99), U.slice)))
        .add(U.time.mul(2.2))
    ).mul(0.004);
    return swell.add(ripple).add(U.hit.mul(0.08));
  });
  // The weave is a few hundredths of the tube's radius, so the vertex's normal stands for its
  // neighbours' along the finite differences.
  const { position: knotPos, shaded } = displace((p, n) => n.mul(weaveAt(p)));
  const knotMat = glassMaterial({ color: 0xe6_e0_f6, roughness: 0.1 });
  knotMat.positionNode = shaded;
  knotMat.iridescenceThicknessNode = filmThickness(220, 900);
  const seam = printIn(knotMat, solid);
  const keyCol = mix(
    cyan,
    amber,
    smoothstep(float(-0.8), float(0.8), cos(along))
  );
  const band = pow(
    sin(along.mul(3).sub(U.bars.mul(PI)))
      .mul(0.5)
      .add(0.5),
    float(6)
  );
  knotMat.emissiveNode = mix(violet, keyCol, band)
    .mul(float(0.08).add(band.mul(0.4)).add(U.hit.mul(0.7)))
    .add(accent.mul(seam.mul(1.6)));
  const trefoil = new THREE.Mesh(
    new THREE.TorusKnotGeometry(0.64, 0.12, 512, 32, 2, 3),
    knotMat
  );
  const trefoilWire = new THREE.Mesh(
    new THREE.TorusKnotGeometry(0.64, 0.12, 160, 8, 2, 3),
    wireMaterial(violet, wireOpacity)
  );
  trefoilWire.material.positionNode = knotPos;

  const ringCount = 4;
  const ri = instanceIndex.toFloat();
  const breathe = sin(U.bars.mul(TWO_PI.div(4)).sub(ri.mul(PI.div(2))))
    .mul(mix(float(0.02), float(0.08), U.open))
    .add(U.hit.mul(0.12).mul(float(1).sub(ri.div(float(ringCount)))));
  const ringMat = new THREE.MeshStandardNodeMaterial({
    color: 0x0c_0a_14,
    metalness: 0.5,
    roughness: 0.26,
  });
  ringMat.positionNode = deform(positionLocal.mul(float(1).add(breathe)));
  const ringSeam = printIn(ringMat, solid);
  const ringT = ri.div(float(ringCount - 1));
  const ringCol = mix(
    mix(cyan, violet, smoothstep(float(0), float(0.5), ringT)),
    amber,
    smoothstep(float(0.5), float(1), ringT)
  );
  ringMat.emissiveNode = ringCol
    .mul(float(0.6).add(U.hit.mul(0.8)))
    .add(accent.mul(ringSeam));
  const orbitRings = new THREE.InstancedMesh(
    new THREE.TorusGeometry(1, 0.02, 12, 256),
    ringMat,
    ringCount
  );
  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const s = new THREE.Vector3();
  const v = new THREE.Vector3();
  for (let j = 0; j < ringCount; j += 1) {
    const r = 1.1 + j * 0.06;
    q.setFromEuler(
      new THREE.Euler(Math.PI * 0.5 + (j - 1.5) * 0.42, (j * Math.PI) / 4, 0)
    );
    s.set(r, r, 1);
    m.compose(v, q, s);
    orbitRings.setMatrixAt(j, m);
  }
  group.add(trefoil, trefoilWire, orbitRings);
  group.rotation.x = 0.36;
  return (dt, moving) => {
    if (moving) {
      group.rotation.y += dt * 0.12;
    }
  };
};

export default knot;
