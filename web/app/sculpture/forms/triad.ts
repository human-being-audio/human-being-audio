// Backplane: the three parts its splitter takes a sound apart into, Sines, Transients and Noise, held
// in a triangle. Open spreads them, Slice sharpens the transients' spikes, Chaos stirs the noise;
// a hit pulls all three back into one sound.

import type { FormBuilder } from "./index.ts";

const triad: FormBuilder = ({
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
    float,
    vec3,
    mix,
    step,
    fract,
    sin,
    exp,
    pow,
    clamp,
    hash,
    rotate,
    instanceIndex,
    positionLocal,
    positionGeometry,
    normalLocal,
    mx_noise_float,
    mx_noise_vec3,
  } = TSL;
  const {
    deform,
    displace,
    printIn,
    filmThickness,
    glassMaterial,
    wireMaterial,
  } = helpers;
  const cyan = vec3(0.22, 0.91, 1);
  const magenta = vec3(1, 0.36, 0.74);
  const amber = vec3(1, 0.7, 0.24);

  // Sines: a smooth body rippling with a single standing wave.
  const sineMat = glassMaterial({ roughness: 0.1 });
  const sine = displace((p) =>
    TSL.normalize(p).mul(
      sin(
        p.y.mul(mix(float(10), float(26), U.formant)).sub(U.time.mul(2.4))
      ).mul(mix(float(0.012), float(0.032), U.open))
    )
  );
  sineMat.positionNode = sine.shaded;
  sineMat.iridescenceThicknessNode = filmThickness(220, 760);
  sineMat.emissiveNode = cyan
    .mul(float(0.08).add(U.hit.mul(0.6)))
    .add(accent.mul(printIn(sineMat, solid).mul(1.6)));
  const sines = new THREE.Mesh(new THREE.SphereGeometry(0.34, 96, 64), sineMat);
  const sinesWire = new THREE.Mesh(
    new THREE.SphereGeometry(0.34, 20, 12),
    wireMaterial(cyan, wireOpacity)
  );
  sinesWire.material.positionNode = sine.position;
  sines.add(sinesWire);

  // Transients: spikes that punch out on every beat.
  const beat = exp(fract(U.bars.mul(4)).mul(-7));
  const spike = pow(
    clamp(mx_noise_float(TSL.normalize(positionGeometry).mul(6.5)), 0, 1),
    float(2.2)
  )
    .mul(mix(float(0.2), float(0.46), U.slice))
    .mul(float(0.55).add(beat.mul(0.45)).add(U.hit.mul(0.5)));
  const urchinMat = glassMaterial({
    color: 0xf0_dd_e8,
    flatShading: true,
    roughness: 0.16,
  });
  urchinMat.positionNode = deform(positionLocal.add(normalLocal.mul(spike)));
  urchinMat.emissiveNode = magenta
    .mul(spike.mul(2.2).add(beat.mul(0.06)))
    .add(accent.mul(printIn(urchinMat, solid).mul(1.6)));
  const transients = new THREE.Mesh(
    new THREE.IcosahedronGeometry(0.26, 12),
    urchinMat
  );
  const urchinWire = new THREE.Mesh(
    new THREE.IcosahedronGeometry(0.26, 2),
    wireMaterial(magenta, wireOpacity)
  );
  urchinWire.material.positionNode = urchinMat.positionNode;
  transients.add(urchinWire);

  // Noise: a swarm of grains in a ball, tumbling and stirred by Chaos.
  const GRAINS = 720;
  const i = instanceIndex.toFloat();
  const h = vec3(hash(i.mul(3)), hash(i.mul(3).add(1)), hash(i.mul(3).add(2)));
  const dir = TSL.normalize(h.sub(0.5).add(0.0001));
  const radius = pow(hash(i.mul(3).add(7)), float(1 / 3)).mul(0.34);
  const stir = mx_noise_vec3(dir.mul(2).add(U.time.mul(0.35))).mul(
    mix(float(0.02), float(0.12), U.chaos)
  );
  const grainMat = new THREE.MeshStandardNodeMaterial({
    color: 0x20_18_0c,
    flatShading: true,
    metalness: 0.6,
    roughness: 0.35,
  });
  const tumble = rotate(
    positionLocal.mul(float(1).add(U.hit)),
    h.mul(U.time.mul(3))
  );
  grainMat.positionNode = deform(
    tumble.add(dir.mul(radius.mul(float(1).add(U.hit.mul(0.6))))).add(stir)
  );
  const twinkle = step(
    0.9,
    fract(h.x.add(U.time.mul(mix(float(0.6), float(2.4), U.chaos))))
  );
  grainMat.emissiveNode = amber
    .mul(float(0.25).add(twinkle.mul(1.2)))
    .add(accent.mul(printIn(grainMat, solid).mul(1.6)));
  const noise = new THREE.InstancedMesh(
    new THREE.TetrahedronGeometry(0.024),
    grainMat,
    GRAINS
  );
  noise.frustumCulled = false;
  const noiseWire = new THREE.Mesh(
    new THREE.IcosahedronGeometry(0.36, 1),
    wireMaterial(amber, wireOpacity)
  );
  noiseWire.material.positionNode = deform(positionLocal);

  const bodies = [sines, transients, noise] as const;
  const orbit = new THREE.Group();
  const rest = [Math.PI / 2, (Math.PI * 7) / 6, (Math.PI * 11) / 6] as const;
  const ringMat = new THREE.MeshStandardNodeMaterial({
    color: 0x0c_0c_12,
    metalness: 0.5,
    roughness: 0.3,
  });
  ringMat.emissiveNode = mix(cyan, amber, step(0, TSL.positionLocal.x))
    .mul(0.5)
    .add(accent.mul(printIn(ringMat, solid)));
  const ring = new THREE.Mesh(
    new THREE.TorusGeometry(1, 0.01, 12, 256),
    ringMat
  );
  orbit.add(...bodies, noiseWire, ring);
  group.add(orbit);
  group.rotation.x = 0.16;

  return (dt, moving) => {
    if (moving) {
      orbit.rotation.z += dt * 0.16;
    }
    const R = (0.5 + 0.32 * U.open.value) * (1 - 0.55 * U.hit.value);
    for (const [k, body] of bodies.entries()) {
      body.position.set(Math.cos(rest[k]) * R, Math.sin(rest[k]) * R, 0);
    }
    noiseWire.position.copy(noise.position);
    ring.scale.setScalar(R);
  };
};

export default triad;
