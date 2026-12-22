// Prism Vein: a refracting triangular prism with the chord's partials fanning out of it as veins of
// dispersed light, low notes cool and the top warm. A hand plays the chord as the plug-in's
// resonator does: a drag across the veins strums them, each vein it crosses ringing, swinging and
// lighting, then dying away, the higher partials quicker; a tap on the prism rings them all, low to
// high, and the prism glows with what still rings.

import type { Node } from "three/webgpu";

import { acrossEyeSq, followHand, handInGroup } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const VEINS = 9;
// Where a vein runs, from the prism's axis along its own direction.
const VEIN_FROM = 0.58;
const VEIN_LENGTH = 0.8;
// The swing bends a vein along its length, so the vein needs vertices along it, not only at its ends.
const VEIN_SEGMENTS = 64;
const DROP = 0.038;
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
  helpers,
  solids,
}) => {
  const {
    float,
    vec3,
    mix,
    smoothstep,
    clamp,
    cos,
    sin,
    uniform,
    instanceIndex,
    instancedDynamicBufferAttribute,
    positionLocal,
    positionGeometry,
    TWO_PI,
  } = TSL;
  const { deform, displace, glassMaterial, lightPipe } = helpers;
  const cyan = vec3(0.22, 0.91, 1);
  const violet = vec3(0.66, 0.34, 0.97);
  const amber = vec3(0.98, 0.72, 0.25);
  // How much of the chord still rings, lighting the prism.
  const chord = uniform(0);
  // Each level of the prism turns against the one below it, and a hit swells it.
  const refract = (p: Node<"vec3">): Node<"vec3"> => {
    const turn = p.y.mul(0.3).add(
      sin(
        p.y.mul(mix(float(1.4), float(3.6), U.formant)).sub(U.bars.mul(TWO_PI))
      )
        .mul(0.16)
        .mul(U.open.add(0.35))
    );
    const swell = U.hit.mul(0.2).add(1);
    const c = cos(turn).mul(swell);
    const sn = sin(turn).mul(swell);
    return vec3(
      p.x.mul(c).add(p.z.mul(sn)),
      p.y.add(sin(U.time.mul(1.4).add(p.y.mul(2))).mul(0.03)),
      p.z.mul(c).sub(p.x.mul(sn))
    ).sub(p);
  };
  const prismMat = glassMaterial({
    film: [180, 920],
    color: 0xdf_e6_f6,
    metalness: 1,
    roughness: 0.13,
  });
  prismMat.positionNode = displace(refract);
  const dye = mix(
    cyan,
    violet,
    smoothstep(float(-0.6), float(0.6), positionGeometry.y)
  );
  prismMat.colorNode = mix(vec3(0.95), dye, 0.4);
  prismMat.emissiveNode = dye.mul(
    float(0.09).add(U.hit.mul(0.7)).add(chord.mul(0.3))
  );
  const prism = new THREE.Mesh(
    solids.prism(solids.polygon(3, 0.66), 1.62, {
      across: 16,
      bevel: 7,
      radius: 0.07,
      rows: 64,
    }),
    prismMat
  );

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
  const lowCol = mix(cyan, violet, clamp(normV.mul(1.6), float(0), float(1)));
  const veinMat = lightPipe(
    mix(lowCol, amber, smoothstep(float(0.55), float(1), normV)).mul(
      float(0.62).add(U.hit.mul(0.8)).add(vein.x.mul(4))
    )
  );
  veinMat.positionNode = deform(
    positionLocal.add(vec3(0, shimmer.add(swing), 0))
  );
  // The partials leave the prism in a rising spiral, the lowest cool at the bottom, the top warm.
  // Each runs thin out of the glass and ends in a drop.
  const veinGeo = new THREE.LatheGeometry(
    Array.from({ length: VEIN_SEGMENTS + 1 }, (_, i) => {
      const t = i / VEIN_SEGMENTS;
      const fromTip = VEIN_LENGTH * (1 - t);
      const drop = Math.max(0, DROP ** 2 - (fromTip - DROP) ** 2);
      return new THREE.Vector2(
        Math.max(Math.sqrt(drop), fromTip > DROP ? 0.013 + 0.007 * t : 0),
        VEIN_FROM + VEIN_LENGTH * t
      );
    }),
    16
  ).rotateX(Math.PI / 2);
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
  group.add(prism, veins);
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
