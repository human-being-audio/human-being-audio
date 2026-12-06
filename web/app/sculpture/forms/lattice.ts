// Prism Vein: a refracting triangular prism with the chord's partials fanning out of it as veins of
// dispersed light, low notes cool and the top warm.

import type { FormBuilder } from "./index.ts";

const lattice: FormBuilder = ({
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
    clamp,
    sin,
    instanceIndex,
    positionLocal,
    positionGeometry,
    normalLocal,
    TWO_PI,
  } = TSL;
  const { deform, printIn, filmThickness, glassMaterial, wireMaterial } =
    helpers;
  const cyan = vec3(0.22, 0.91, 1);
  const violet = vec3(0.66, 0.34, 0.97);
  const amber = vec3(0.98, 0.72, 0.25);
  const refract = Fn(() => {
    const { y } = positionGeometry;
    const twist = sin(
      y.mul(mix(float(2.4), float(7), U.formant)).sub(U.bars.mul(TWO_PI))
    )
      .mul(0.055)
      .mul(U.open.add(0.35));
    const pulse = U.hit.mul(0.14);
    return vec3(
      normalLocal.x.mul(twist.add(pulse)),
      sin(U.time.mul(1.4).add(y.mul(2))).mul(0.03),
      normalLocal.z.mul(twist.add(pulse))
    );
  })();
  const prismPos = deform(positionLocal.add(refract));
  const prismMat = glassMaterial({
    color: 0xdf_e6_f6,
    flatShading: true,
    roughness: 0.08,
  });
  prismMat.positionNode = prismPos;
  prismMat.iridescenceThicknessNode = filmThickness(180, 920);
  prismMat.emissiveNode = mix(
    cyan,
    violet,
    smoothstep(float(-0.6), float(0.6), positionGeometry.y)
  )
    .mul(float(0.1).add(U.hit.mul(0.7)))
    .add(accent.mul(printIn(prismMat, solid).mul(1.6)));
  const prism = new THREE.Mesh(
    new THREE.CylinderGeometry(0.56, 0.56, 1.55, 3, 64),
    prismMat
  );
  const prismWire = new THREE.Mesh(
    new THREE.CylinderGeometry(0.56, 0.56, 1.55, 3, 8),
    wireMaterial(cyan, wireOpacity)
  );
  prismWire.material.positionNode = prismPos;

  const veinCount = 9;
  const vi = instanceIndex.toFloat();
  const normV = vi.div(float(veinCount - 1));
  const shimmer = sin(
    U.bars
      .mul(TWO_PI)
      .mul(float(1).add(normV.mul(2)))
      .sub(vi.mul(0.7))
  )
    .mul(mix(float(0.05), float(0.18), U.slice))
    .add(U.hit.mul(0.22));
  const veinMat = new THREE.MeshStandardNodeMaterial({
    color: 0x09_10_1a,
    metalness: 0.5,
    roughness: 0.2,
  });
  veinMat.positionNode = deform(positionLocal.add(vec3(0, shimmer, 0)));
  const veinSeam = printIn(veinMat, solid);
  const lowCol = mix(cyan, violet, clamp(normV.mul(1.6), float(0), float(1)));
  veinMat.emissiveNode = mix(
    lowCol,
    amber,
    smoothstep(float(0.55), float(1), normV)
  )
    .mul(float(0.75).add(U.hit.mul(0.8)))
    .add(accent.mul(veinSeam));
  // The partials leave the prism in a rising spiral, the lowest cool at the bottom, the top warm.
  const veinGeo = new THREE.CylinderGeometry(0.02, 0.02, 0.8, 16, 1)
    .rotateX(Math.PI / 2)
    .translate(0, 0, 0.98);
  const veins = new THREE.InstancedMesh(veinGeo, veinMat, veinCount);
  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const s = new THREE.Vector3(1, 1, 1);
  const v = new THREE.Vector3();
  for (let j = 0; j < veinCount; j += 1) {
    const t = j / (veinCount - 1) - 0.5;
    v.set(0, t * 1.15, 0);
    q.setFromEuler(
      new THREE.Euler(-t * 0.35, (j / veinCount) * Math.PI * 2, 0, "YXZ")
    );
    m.compose(v, q, s);
    veins.setMatrixAt(j, m);
  }
  group.add(prism, prismWire, veins);
  group.rotation.x = 0.32;
  return (dt, moving) => {
    if (moving) {
      group.rotation.y += dt * 0.14;
    }
  };
};

export default lattice;
