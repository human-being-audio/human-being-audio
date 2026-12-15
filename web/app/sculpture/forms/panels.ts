// Pairwise: two glass panels on one hinge, each carrying its own filter's resonance as a ridge that
// sweeps across it on the bar. Formant moves the ridges, Open raises them, Slice adds fine teeth.

import type { Node } from "three/webgpu";

import type { FormBuilder } from "./index.ts";

const panels: FormBuilder = ({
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
    sin,
    cos,
    abs,
    instanceIndex,
    positionGeometry,
    TWO_PI,
  } = TSL;
  const { displace, printIn, filmThickness, glassMaterial, wireMaterial } =
    helpers;
  const gold = vec3(0.86, 0.8, 0.22);
  const violet = vec3(0.62, 0.56, 0.98);
  const idx = instanceIndex.toFloat();
  const side = idx.mul(2).sub(1);
  // g is a point in its leaf's own coordinates.
  const reliefAt = Fn(([g]: [Node<"vec3">]) => {
    // Each panel's cutoff, swept on the bar in opposite directions; the ridge is its resonance.
    const sweep = sin(U.bars.mul(TWO_PI.div(4)).add(idx.mul(1.9))).mul(
      mix(float(0.1), float(0.3), U.slice)
    );
    const centre = mix(float(-0.22), float(0.22), U.formant)
      .mul(side)
      .add(sweep);
    const ridge = float(1).sub(
      smoothstep(float(0), float(0.2), abs(g.x.sub(centre)))
    );
    const teeth = sin(
      g.x.mul(mix(float(18), float(46), U.slice)).sub(U.time.mul(1.3))
    )
      .mul(0.012)
      .mul(U.slice.add(0.15));
    const drift = cos(g.y.mul(2.6).add(U.time.mul(0.6)).add(idx.mul(2.1)))
      .mul(U.chaos)
      .mul(0.07);
    return ridge
      .mul(mix(float(0.06), float(0.24), U.open))
      .mul(float(1).add(U.hit.mul(0.8)))
      .add(teeth)
      .add(drift);
  });
  // The inverse of each leaf's matrix (set below): it turns about the hinge by -side * 0.34.
  const turn = side.mul(-0.34);
  const toLeaf = (p: Node<"vec3">): Node<"vec3"> => {
    const c = cos(turn);
    const sn = sin(turn);
    const x = p.x.sub(side.mul(c.mul(0.49).add(0.03)));
    const z = p.z.add(side.mul(sn.mul(0.49)));
    return vec3(c.mul(x).sub(sn.mul(z)), p.y, sn.mul(x).add(c.mul(z)));
  };
  const relief = reliefAt(positionGeometry);
  const { position, shaded } = displace((p) => vec3(0, 0, reliefAt(toLeaf(p))));
  const mat = glassMaterial({
    color: 0xe9_e6_da,
    roughness: 0.14,
  });
  mat.positionNode = shaded;
  mat.iridescenceThicknessNode = filmThickness(260, 900);
  const seam = printIn(mat, solid);
  const tint = mix(gold, violet, idx);
  mat.emissiveNode = tint
    .mul(abs(relief).mul(3.2).add(0.04))
    .add(accent.mul(seam.mul(1.6)))
    .add(tint.mul(U.hit.mul(0.45)));
  const leaves = new THREE.InstancedMesh(
    new THREE.BoxGeometry(0.98, 1.9, 0.07, 64, 48, 1),
    mat,
    2
  );
  const wire = new THREE.InstancedMesh(
    new THREE.BoxGeometry(0.98, 1.9, 0.07, 12, 18, 1),
    wireMaterial(gold, wireOpacity),
    2
  );
  wire.material.positionNode = position;
  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const s = new THREE.Vector3(1, 1, 1);
  const v = new THREE.Vector3();
  const up = new THREE.Vector3(0, 1, 0);
  for (let j = 0; j < 2; j += 1) {
    const dir = j * 2 - 1;
    const angle = -dir * 0.34;
    // Each leaf turns about the hinge between them.
    v.set(
      dir * (0.03 + 0.49 * Math.cos(angle)),
      0,
      -dir * 0.49 * Math.sin(angle)
    );
    q.setFromAxisAngle(up, angle);
    m.compose(v, q, s);
    leaves.setMatrixAt(j, m);
  }
  wire.instanceMatrix = leaves.instanceMatrix;

  const hingeMat = new THREE.MeshStandardNodeMaterial({
    color: 0x0b_0c_10,
    metalness: 0.4,
    roughness: 0.25,
  });
  hingeMat.emissiveNode = accent.mul(
    float(0.8).add(U.hit.mul(0.8)).add(printIn(hingeMat, solid))
  );
  const hinge = new THREE.Mesh(
    new THREE.CylinderGeometry(0.03, 0.03, 2, 24, 1),
    hingeMat
  );
  group.add(leaves, wire, hinge);
  group.rotation.x = 0.12;
  return (dt, moving) => {
    if (moving) {
      group.rotation.y += dt * 0.11;
    }
  };
};

export default panels;
