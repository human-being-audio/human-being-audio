// Prism Vein: a refracting triangular prism with the chord's partials fanning out of it as veins of
// dispersed light, low notes cool and the top warm. A hand plays the chord as the plug-in's
// resonator does: a drag across the veins strums them, each vein it crosses ringing, swinging and
// lighting, then dying away, the higher partials quicker; a tap on the prism rings them all, low to
// high, and the prism glows with what still rings.

import { acrossEyeSq, followHand, handInGroup } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const VEINS = 9;
// Where a vein runs, from the prism's axis along its own direction.
const VEIN_FROM = 0.58;
const VEIN_LENGTH = 0.8;
// The swing bends a vein along its length, so the vein needs vertices along it, not only at its ends.
const VEIN_SEGMENTS = 24;
// How close across the eye's line the hand must pass a vein to strum it.
const STRUM_REACH = 0.11;
// A struck vein: how fast it swings (the lowest; each partial up swings faster), how far, and how
// long it rings (the lowest; each partial up dies quicker).
const SWING_HZ = 2.6;
const SWING_HZ_STEP = 0.6;
const SWING = 0.13;
const RING_TAU = 1.6;
const RING_TAU_STEP = 0.1;
const MAX_RING = 1.4;
// A chord rolls up from the lowest partial, this far apart.
const ROLL = 0.035;
const REST = 1e-3;

const lattice: FormBuilder = ({
  THREE,
  TSL,
  U,
  stage,
  hand,
  id,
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
    uniform,
    instanceIndex,
    instancedDynamicBufferAttribute,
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
  // How much of the chord still rings, lighting the prism.
  const chord = uniform(0);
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
    .mul(float(0.1).add(U.hit.mul(0.7)).add(chord.mul(0.3)))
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

  const veinCount = VEINS;
  // Per vein: how hard it rings, and where its swing is now (the ring times its swing's sine).
  const veinData = new Float32Array(VEINS * 2);
  const veinAttribute = new THREE.InstancedBufferAttribute(veinData, 2);
  const vein = instancedDynamicBufferAttribute<"vec2">(veinAttribute, "vec2");
  const along = positionGeometry.z.sub(VEIN_FROM).div(VEIN_LENGTH).clamp(0, 1);
  const swing = vein.y.mul(sin(along.mul(Math.PI))).mul(SWING);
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
  veinMat.positionNode = deform(
    positionLocal.add(vec3(0, shimmer.add(swing), 0))
  );
  const veinSeam = printIn(veinMat, solid);
  const lowCol = mix(cyan, violet, clamp(normV.mul(1.6), float(0), float(1)));
  veinMat.emissiveNode = mix(
    lowCol,
    amber,
    smoothstep(float(0.55), float(1), normV)
  )
    .mul(float(0.75).add(U.hit.mul(0.8)).add(vein.x.mul(4)))
    .add(accent.mul(veinSeam));
  // The partials leave the prism in a rising spiral, the lowest cool at the bottom, the top warm.
  const veinGeo = new THREE.CylinderGeometry(
    0.02,
    0.02,
    VEIN_LENGTH,
    16,
    VEIN_SEGMENTS
  )
    .rotateX(Math.PI / 2)
    .translate(0, 0, VEIN_FROM + VEIN_LENGTH / 2);
  const veins = new THREE.InstancedMesh(veinGeo, veinMat, veinCount);
  // Their shader swings them, so their bounds would lie.
  veins.frustumCulled = false;
  // Points along each vein, in the sculpture's frame, where the hand can strum it.
  const strumAt: InstanceType<typeof THREE.Vector3>[][] = [];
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
    const way = new THREE.Vector3(0, 0, 1).applyQuaternion(q);
    strumAt.push(
      [0.15, 0.5, 0.85].map((k) =>
        way
          .clone()
          .multiplyScalar(VEIN_FROM + VEIN_LENGTH * k)
          .add(v)
      )
    );
  }
  group.add(prism, prismWire, veins);
  group.rotation.x = 0.32;

  const follower = followHand(hand, stage, id);
  const toGroup = new THREE.Quaternion();
  const point = new THREE.Vector3();
  const flick = new THREE.Vector3();
  const eye = new THREE.Vector3();
  const ring = Array.from({ length: VEINS }, () => 0);
  const phase = Array.from({ length: VEINS }, () => 0);
  const near = Array.from({ length: VEINS }, () => false);
  // Veins of a rolled chord still to sound, with how long until each does.
  const rolling: { vein: number; wait: number }[] = [];
  let struckThisPress = false;
  let rollPower = 1;

  const strike = (j: number, power: number): void => {
    ring[j] = Math.min(MAX_RING, ring[j] + power);
    phase[j] = 0;
    follower.flash(0.04 * power);
  };

  const rollChord = (power: number): void => {
    rolling.length = 0;
    for (let j = 0; j < VEINS; j += 1) {
      rolling.push({ vein: j, wait: j * ROLL });
    }
    rollPower = power;
  };

  const reach = STRUM_REACH * STRUM_REACH;
  const strum = (pressed: boolean): void => {
    handInGroup(hand, group, toGroup, point, flick, eye);
    const speed = flick.length();
    for (let j = 0; j < VEINS; j += 1) {
      const isNear = strumAt[j].some((p) => acrossEyeSq(p, point, eye) < reach);
      if (isNear && (pressed || !near[j])) {
        strike(j, Math.min(1, 0.55 + speed * 0.25));
        struckThisPress = true;
      }
      near[j] = isNear;
    }
  };

  const play = (dt: number): void => {
    const now = follower.step();
    if (now.pressed) {
      struckThisPress = false;
      strum(true);
    } else if (now.held) {
      strum(false);
    }
    if ((now.tapped && !struckThisPress) || now.hit) {
      rollChord(now.hit ? 1.2 : 1);
    }
    for (let k = rolling.length - 1; k >= 0; k -= 1) {
      rolling[k].wait -= dt;
      if (rolling[k].wait <= 0) {
        strike(rolling[k].vein, rollPower);
        rolling.splice(k, 1);
      }
    }
    let sum = 0;
    for (let j = 0; j < VEINS; j += 1) {
      ring[j] *= Math.exp(-dt / (RING_TAU - j * RING_TAU_STEP));
      if (ring[j] < REST) {
        ring[j] = 0;
      }
      phase[j] = (phase[j] + dt * (SWING_HZ + j * SWING_HZ_STEP)) % 1;
      veinData[j * 2] = ring[j];
      veinData[j * 2 + 1] = ring[j] * Math.sin(phase[j] * Math.PI * 2);
      sum += ring[j];
    }
    veinAttribute.needsUpdate = true;
    chord.value = Math.min(1, sum / 4);
  };

  return {
    busy: () =>
      follower.holding() || rolling.length > 0 || ring.some((r) => r > 0),
    update: (dt, moving) => {
      if (moving) {
        group.rotation.y += dt * 0.14;
      }
      play(dt);
    },
  };
};

export default lattice;
