// Continuum: optimal transport drawn as light. Strands carry each slice of a source spectrum to its
// place in the target along the cheapest path; in one dimension that map is monotone, so no two
// strands ever cross. Formant warps the target distribution, Open bows the paths, and pulses run
// from source to target as the spectrum moves.

import type { Node } from "three/webgpu";

import type { FormBuilder } from "./index.ts";

const geodesic: FormBuilder = ({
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
    step,
    fract,
    sin,
    cos,
    abs,
    sign,
    pow,
    cross,
    normalize,
    instanceIndex,
    positionGeometry,
    PI,
  } = TSL;
  const { deform, printIn, glassMaterial, wireMaterial } = helpers;
  const STRANDS = 28;
  const X = 1.3;
  const citrine = vec3(1, 0.82, 0.3);
  const teal = vec3(0.16, 0.86, 0.82);

  const ends = (u: Node<"float">) => {
    const s = u.mul(2).sub(1);
    const e = mix(float(0.45), float(2.2), U.formant);
    const target = sign(s).mul(pow(abs(s), e));
    const wobble = sin(U.bars.mul(PI.div(2)).add(u.mul(6)))
      .mul(0.06)
      .mul(U.chaos);
    return { ys: s.mul(0.95), yt: target.add(wobble).mul(0.95) };
  };

  const uOf = (index: typeof instanceIndex) =>
    index.toFloat().add(0.5).div(STRANDS);

  // A strand of the geometry's tube, bent along its path: t runs source → target, and the unit
  // circle of the cylinder's cross-section is laid across the path's analytic tangent.
  const strand = (radius: number) =>
    Fn(() => {
      const u = uOf(instanceIndex);
      const { ys, yt } = ends(u);
      const t = positionGeometry.y.add(0.5);
      const ease = smoothstep(0, 1, t);
      const bow = mix(float(0.5), float(1.6), U.open).mul(u.sub(0.5));
      const centre = vec3(
        mix(float(-X), float(X), t),
        mix(ys, yt, ease),
        sin(PI.mul(t)).mul(bow)
      );
      const tangent = normalize(
        vec3(
          2 * X,
          yt.sub(ys).mul(t.mul(6).mul(float(1).sub(t))),
          PI.mul(cos(PI.mul(t))).mul(bow)
        )
      );
      const n1 = normalize(cross(tangent, vec3(0, 0, 1)));
      const n2 = cross(tangent, n1);
      const r = float(radius).mul(float(1).add(U.hit.mul(1.5)));
      return deform(
        centre
          .add(n1.mul(positionGeometry.x.mul(r)))
          .add(n2.mul(positionGeometry.z.mul(r)))
      );
    })();

  const strandMat = new THREE.MeshStandardNodeMaterial({
    color: 0x1a_1a_22,
    flatShading: true,
    metalness: 0.6,
    roughness: 0.3,
  });
  strandMat.positionNode = strand(0.013);
  const seam = printIn(strandMat, solid);
  const t = positionGeometry.y.add(0.5);
  const u = uOf(instanceIndex);
  const pulse = pow(fract(t.sub(U.time.mul(0.22)).sub(u.mul(0.37))), float(10));
  strandMat.emissiveNode = mix(teal, citrine, t)
    .mul(float(0.16).add(pulse.mul(1.4)).add(U.hit.mul(0.6)))
    .add(accent.mul(seam.mul(1.6)));
  const strands = new THREE.InstancedMesh(
    new THREE.CylinderGeometry(1, 1, 1, 8, 160, true),
    strandMat,
    STRANDS
  );
  const wire = new THREE.InstancedMesh(
    new THREE.CylinderGeometry(1, 1, 1, 3, 32, true),
    wireMaterial(teal, wireOpacity),
    STRANDS
  );
  wire.material.positionNode = strand(0.03);

  // The two distributions' samples: a bead where each strand leaves and where it lands.
  const beadMat = glassMaterial({ roughness: 0.12 });
  beadMat.positionNode = Fn(() => {
    const isTarget = step(STRANDS - 0.5, instanceIndex.toFloat());
    const bu = instanceIndex
      .toFloat()
      .sub(isTarget.mul(STRANDS))
      .add(0.5)
      .div(STRANDS);
    const { ys, yt } = ends(bu);
    const centre = vec3(
      mix(float(-X), float(X), isTarget),
      mix(ys, yt, isTarget),
      0
    );
    return deform(
      positionGeometry.mul(float(0.034).add(U.hit.mul(0.02))).add(centre)
    );
  })();
  beadMat.emissiveNode = mix(
    teal,
    citrine,
    step(STRANDS - 0.5, instanceIndex.toFloat())
  )
    .mul(0.5)
    .add(accent.mul(printIn(beadMat, solid).mul(1.6)));
  const beads = new THREE.InstancedMesh(
    new THREE.IcosahedronGeometry(1, 2),
    beadMat,
    STRANDS * 2
  );

  const railMat = new THREE.MeshStandardNodeMaterial({
    color: 0x0c_0c_12,
    metalness: 0.4,
    roughness: 0.4,
  });
  railMat.emissiveNode = mix(teal, citrine, step(0, TSL.positionWorld.x))
    .mul(0.45)
    .add(accent.mul(printIn(railMat, solid)));
  const rails = [-X, X].map((x) => {
    const rail = new THREE.Mesh(
      new THREE.CylinderGeometry(0.009, 0.009, 2.05, 12, 1),
      railMat
    );
    rail.position.x = x;
    return rail;
  });
  for (const m of [strands, wire, beads]) {
    m.frustumCulled = false;
  }
  group.add(strands, wire, beads, ...rails);
  group.rotation.set(0.18, -0.38, 0);
};

export default geodesic;
