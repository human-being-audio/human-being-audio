// Ligature: a voice-led trefoil carrying key A to key B, with a bright bridge travelling the strand,
// ringed by its four section orbits.
export default function knot({ THREE, TSL, U, group, solid, wireOpacity, accent, helpers }) {
  const { Fn, float, vec3, mix, smoothstep, floor, sin, cos, pow, atan, instanceIndex, positionLocal, positionGeometry, normalLocal, PI, TWO_PI } = TSL;
  const { deform, printIn, filmThickness, glassMaterial, wireMaterial } = helpers;
  const violet = vec3(0.66, 0.52, 1.0);
  const cyan = vec3(0.22, 0.91, 1.0);
  const amber = vec3(0.96, 0.65, 0.22);
  // Angle around the knot's centre; whole-number multiples keep the wave seamless where atan wraps.
  const along = atan(positionGeometry.y, positionGeometry.x);
  const weave = Fn(() => {
    const lobes = floor(mix(float(3), float(9.99), U.formant));
    const swell = sin(along.mul(lobes).sub(U.bars.mul(TWO_PI))).mul(0.016).mul(U.open.add(0.35));
    const ripple = sin(along.mul(floor(mix(float(12), float(36.99), U.slice))).add(U.time.mul(2.2))).mul(0.004);
    return normalLocal.mul(swell.add(ripple).add(U.hit.mul(0.08)));
  })();
  const knotPos = deform(positionLocal.add(weave));
  const knotMat = glassMaterial({ color: 0xe6e0f6, roughness: 0.1 });
  knotMat.positionNode = knotPos;
  knotMat.iridescenceThicknessNode = filmThickness(220, 900);
  const seam = printIn(knotMat, solid);
  const keyCol = mix(cyan, amber, smoothstep(float(-0.8), float(0.8), cos(along)));
  const band = pow(sin(along.mul(3).sub(U.bars.mul(PI))).mul(0.5).add(0.5), float(6));
  knotMat.emissiveNode = mix(violet, keyCol, band)
    .mul(float(0.08).add(band.mul(0.4)).add(U.hit.mul(0.7)))
    .add(accent.mul(seam.mul(1.6)));
  const knot = new THREE.Mesh(new THREE.TorusKnotGeometry(0.64, 0.12, 720, 48, 2, 3), knotMat);
  const knotWire = new THREE.Mesh(new THREE.TorusKnotGeometry(0.64, 0.12, 160, 8, 2, 3), wireMaterial(violet, wireOpacity));
  knotWire.material.positionNode = knotPos;

  const ringCount = 4;
  const ri = instanceIndex.toFloat();
  const breathe = sin(U.bars.mul(TWO_PI.div(4)).sub(ri.mul(PI.div(2))))
    .mul(mix(float(0.02), float(0.08), U.open))
    .add(U.hit.mul(0.12).mul(float(1).sub(ri.div(float(ringCount)))));
  const ringMat = new THREE.MeshStandardNodeMaterial({ color: 0x0c0a14, roughness: 0.26, metalness: 0.5 });
  ringMat.positionNode = deform(positionLocal.mul(float(1).add(breathe)));
  const ringSeam = printIn(ringMat, solid);
  const ringT = ri.div(float(ringCount - 1));
  const ringCol = mix(mix(cyan, violet, smoothstep(float(0), float(0.5), ringT)), amber, smoothstep(float(0.5), float(1), ringT));
  ringMat.emissiveNode = ringCol.mul(float(0.6).add(U.hit.mul(0.8))).add(accent.mul(ringSeam));
  const rings = new THREE.InstancedMesh(new THREE.TorusGeometry(1.0, 0.02, 20, 360), ringMat, ringCount);
  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const s = new THREE.Vector3();
  const v = new THREE.Vector3();
  for (let j = 0; j < ringCount; j++) {
    const r = 1.1 + j * 0.06;
    q.setFromEuler(new THREE.Euler(Math.PI * 0.5 + (j - 1.5) * 0.42, (j * Math.PI) / 4, 0));
    s.set(r, r, 1);
    m.compose(v, q, s);
    rings.setMatrixAt(j, m);
  }
  group.add(knot, knotWire, rings);
  group.rotation.x = 0.36;
  return (dt, moving) => {
    if (moving) group.rotation.y += dt * 0.12;
  };
}
