// Pole Field: three interlocking Euclidean rings. Each ring's steps are the onsets of its rhythm,
// lit by a soft light that travels it; Slice sets how many steps sound, Open tilts the rings apart.
// The blueprint draws each ring as its n-gon; the solid is the smooth hoop.
export default function rings({ THREE, TSL, U, stage, group, solid, wireOpacity, accent, helpers }) {
  const { float, mix, step, floor, fract, abs, clamp, exp, mod, instanceIndex, positionLocal, normalLocal } = TSL;
  const { deform, printIn, glassMaterial, wireMaterial } = helpers;
  const defs = [
    { n: 8, k: 3, r: 0.64, tilt: [0.95, 0.1, 0.2] },
    { n: 12, k: 5, r: 1.0, tilt: [-0.45, 0.65, 0] },
    { n: 16, k: 7, r: 1.36, tilt: [0.25, -0.3, 0.85] },
  ];
  const groups = defs.map(({ n, k, r, tilt }, ri) => {
    const g = new THREE.Group();
    g.rotation.set(...tilt);
    const hoopMat = glassMaterial({ metalness: 0.85, roughness: 0.18, color: 0xdedcf0 });
    hoopMat.positionNode = deform(positionLocal);
    hoopMat.emissiveNode = accent.mul(printIn(hoopMat, solid).mul(1.6));
    const hoop = new THREE.Mesh(new THREE.TorusGeometry(r, 0.03, 24, 320), hoopMat);
    const wire = new THREE.Mesh(new THREE.TorusGeometry(r, 0.03, 3, n), wireMaterial(accent, wireOpacity));
    wire.material.positionNode = deform(positionLocal);

    const s = instanceIndex.toFloat();
    const kEff = clamp(floor(mix(float(k * 0.5), float(Math.min(n, k * 1.7)), U.slice)), 1, n);
    const onset = step(mod(s.mul(kEff), float(n)), kEff.sub(0.5));
    const head = fract(U.bars.mul(ri % 2 ? -0.5 : 0.5).add(ri * 0.13));
    const dist = abs(fract(s.div(n).sub(head).add(0.5)).sub(0.5)).mul(n);
    const glow = exp(dist.mul(dist).mul(-0.7)).mul(onset);
    const nodeMat = glassMaterial({ flatShading: true, color: 0xffffff, roughness: 0.1 });
    nodeMat.positionNode = deform(
      positionLocal.add(normalLocal.mul(onset.mul(mix(float(0.015), float(0.045), U.open)).add(glow.mul(0.03)))),
    );
    const seam = printIn(nodeMat, solid);
    nodeMat.emissiveNode = accent.mul(glow.mul(0.8).add(onset.mul(0.12)).add(U.hit.mul(0.5)).add(seam.mul(1.6)));
    const nodes = new THREE.InstancedMesh(new THREE.IcosahedronGeometry(1, 1), nodeMat, n);
    const m = new THREE.Matrix4();
    for (let j = 0; j < n; j++) {
      const ang = (j / n) * Math.PI * 2;
      m.makeScale(0.06, 0.06, 0.06).setPosition(Math.cos(ang) * r, Math.sin(ang) * r, 0);
      nodes.setMatrixAt(j, m);
    }
    g.add(hoop, wire, nodes);
    group.add(g);
    return { g, tilt };
  });
  const coreMat = glassMaterial({ roughness: 0.08 });
  coreMat.emissiveNode = accent.mul(U.swell.mul(0.2).add(U.hit.mul(0.8)).add(printIn(coreMat, solid).mul(1.6)));
  group.add(new THREE.Mesh(new THREE.IcosahedronGeometry(0.24, 6), coreMat));
  let spin = 0;
  return (dt, moving) => {
    if (moving) spin += dt;
    const open = 0.6 + stage.macros.open * 0.8;
    groups.forEach(({ g, tilt }, i) => {
      g.rotation.x = tilt[0] * open;
      g.rotation.y = tilt[1] * open + spin * 0.03 * (i + 1);
      g.rotation.z = tilt[2] + spin * (0.12 + i * 0.05) * (i % 2 ? -1 : 1);
    });
  };
}
