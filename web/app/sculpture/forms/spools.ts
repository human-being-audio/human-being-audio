// The four echoes on Remanence's tape loop follow its Dotted pattern at a quarter-note base.
import type { FormBuilder, ThreeWebGpuModule } from "./index.ts";

const PITCH = 0.34;
const TAP = 3 / 16;
const BASE = -0.47;

// A straight playback run and a loose return. Roll the broad face of the tape towards
// the viewer as it crests, keeping the same cross section all the way round.
const ribbon = (THREE: ThreeWebGpuModule, steps: number, sides: number) => {
  const path = new THREE.CatmullRomCurve3(
    [
      [-0.73, BASE, 0],
      [0, BASE, 0],
      [0.73, BASE, 0],
      [1.09, -0.32, -0.05],
      [1.02, 0.05, -0.15],
      [0.45, 0.33, -0.31],
      [-0.38, 0.747, 0.04],
      [-0.86, 0.5, 0.29],
      [-1.1, -0.14, 0.13],
    ].map(([x, y, z]) => new THREE.Vector3(x, y, z)),
    true
  );
  const points: number[] = [];
  const indices: number[] = [];
  const normal = new THREE.Vector3();
  const across = new THREE.Vector3();
  const vertex = new THREE.Vector3();
  for (let i = 0; i < steps; i += 1) {
    const p = path.getPointAt(i / steps);
    const along = path.getTangentAt(i / steps);
    normal
      .set(along.y, -along.x, 0)
      .normalize()
      .applyAxisAngle(along, p.y * 1.46 + 0.43 + p.x * (p.y - BASE) * 0.48);
    across.crossVectors(normal, along);
    for (let j = 0; j < sides; j += 1) {
      const a = (j * Math.PI * 2) / sides;
      vertex
        .copy(p)
        .addScaledVector(normal, 0.029 * Math.cos(a))
        .addScaledVector(across, 0.145 * Math.sin(a));
      points.push(vertex.x, vertex.y, vertex.z);
      const k = i * sides + j;
      const l = i * sides + ((j + 1) % sides);
      const next = ((i + 1) % steps) * sides;
      indices.push(k, next + j, l, l, next + j, next + ((j + 1) % sides));
    }
  }
  const geometry = new THREE.BufferGeometry();
  geometry.setAttribute(
    "position",
    new THREE.Float32BufferAttribute(points, 3)
  );
  geometry.setIndex(indices);
  geometry.computeVertexNormals();
  return geometry;
};

const spools: FormBuilder = ({
  THREE,
  TSL,
  U,
  group,
  solid,
  wireOpacity,
  accent,
  helpers,
  addons,
}) => {
  const {
    vec3,
    float,
    abs,
    exp,
    fract,
    instanceIndex,
    positionGeometry,
    smoothstep,
  } = TSL;
  const { printIn, wireMaterial, displace, glassMaterial, filmThickness } =
    helpers;
  const { position, shaded } = displace(() => vec3(0));

  const tape = glassMaterial({
    color: 0xff_dd_ab,
    roughness: 0.19,
    iridescence: 0.58,
  });
  tape.positionNode = shaded;
  tape.iridescenceThicknessNode = filmThickness(240, 740);
  const pass = fract(U.bars).div(TAP).sub(2.5).mul(PITCH);
  const light = exp(abs(positionGeometry.x.sub(pass)).mul(-12)).mul(
    float(1).sub(smoothstep(BASE, BASE + 0.18, positionGeometry.y))
  );
  tape.emissiveNode = accent.mul(
    float(0.128).add(light.mul(3)).add(U.hit).add(printIn(tape, solid))
  );
  const loop = new THREE.Mesh(ribbon(THREE, 112, 14), tape);
  const wire = new THREE.Mesh(
    ribbon(THREE, 48, 4),
    wireMaterial(accent, wireOpacity)
  );
  wire.material.positionNode = position;

  const glass = glassMaterial({ color: 0xff_f6_f0, roughness: 0.16 });
  glass.positionNode = shaded;
  glass.iridescenceThicknessNode = filmThickness(300, 760);
  const i = instanceIndex.toFloat();
  const age = fract(U.bars.sub(i.add(1).mul(TAP)));
  const echo = exp(age.mul(-19)).mul(float(1).sub(i.mul(0.18)));
  const warmth = TSL.mix(vec3(1, 0.48, 0.13), vec3(0.31, 0.83, 0.98), i.div(3));
  glass.emissiveNode = warmth
    .mul(float(0.23).add(echo.mul(2.4)).add(U.hit))
    .add(accent.mul(printIn(glass, solid)));
  const heads = new THREE.InstancedMesh(
    new addons.RoundedBoxGeometry(0.164, 1, 0.33, 2, 0.045),
    glass,
    4
  );
  heads.name = "Echoes";
  const m = new THREE.Matrix4();
  for (let n = 0; n < 4; n += 1) {
    const h = 0.755 * 0.76 ** n;
    m.makeRotationZ(-0.32).scale(new THREE.Vector3(1, h, 1));
    m.setPosition((n - 1.5) * PITCH, 0.054 - 0.065 * n, 0);
    heads.setMatrixAt(n, m);
  }
  group.add(loop, heads, wire);
  let azimuth = 0;
  loop.onBeforeRender = (_renderer, _scene, camera) => {
    azimuth = Math.atan2(camera.position.x, camera.position.z);
  };
  return () => {
    group.rotation.set(
      0.16,
      azimuth - 0.38 + Math.sin(U.time.value * 0.39) * 0.21,
      0.035,
      "YXZ"
    );
  };
};
export default spools;
