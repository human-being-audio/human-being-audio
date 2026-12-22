// Peak Mantle: a razor ceiling bar over sixteen dispersed glass waveform ridges, with a
// translucent shaved peak crest hovering above it. Slice chirps the ridges on the bar, Open raises
// them and Chaos ripples them. A hand drives the mix into the ceiling: a press lifts the ridges
// under it, higher the longer it is held (and, with a mouse, the further it drags up), and the
// ceiling holds the line, each ridge that reaches it flattening against it while the bar glows with
// how much it holds back and the crest lights above. Let go and the limiter releases them. The
// ridges turn to face the player as the camera goes round.

import type { Node } from "three/webgpu";

import { followHand, handInGroup } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const RIDGE_COUNT = 16;
const SPAN = 1.92;
// The bar's underside, and how soft the ceiling's knee is.
const CEILING = 0.438;
const KNEE = 0.02;
// A press's drive, in each ridge's headroom (1 brings its top to the bar): where it starts, how fast
// holding builds it, what a drag up adds, and the most.
const PRESS_DRIVE = 0.4;
const HOLD_RATE = 0.9;
const DRAG_GAIN = 0.9;
const MAX_DRIVE = 1.6;
// How wide the hand's push reaches either side, in ridge spans.
const SPREAD = 0.3;
const ATTACK = 24;
const RELEASE_TAU = 0.3;
// What the ceiling holds back, summed over the ridges, when the bar is fully lit.
const HELD_FULL = 1.2;
const HIT_DRIVE = 0.9;
const TILT = 0.18;
const REST = 1e-3;

// A ridge's place, height and the top of its box, in the group's frame.
const ridgeX = (t: number): number => (t - 0.5) * SPAN;
const ridgeHeight = (t: number): number => 0.38 + 0.62 * Math.sin(t * Math.PI);
const ridgeY = (h: number): number => -0.22 + (h - 1) * 0.16;
const ridgeTop = (h: number): number => ridgeY(h) + 0.36 * h;

const horizon: FormBuilder = ({
  THREE,
  TSL,
  U,
  stage,
  hand,
  id,
  group,
  accent,
  helpers,
  solids,
}) => {
  const {
    float,
    vec3,
    mix,
    sin,
    cos,
    abs,
    min,
    max,
    exp,
    log,
    uniform,
    instanceIndex,
    instancedDynamicBufferAttribute,
    positionLocal,
    TWO_PI,
  } = TSL;
  const { deform, displace, glassMaterial, lightPipe } = helpers;

  const amber = vec3(0.96, 0.78, 0.24);
  const cyan = vec3(0.24, 0.82, 0.94);
  const white = vec3(1, 0.96, 0.88);
  const idx = instanceIndex.toFloat();
  const norm = idx.div(RIDGE_COUNT - 1);
  const arch = sin(norm.mul(Math.PI));

  // Per ridge, the lift the hand drives into it.
  const pushData = new Float32Array(RIDGE_COUNT);
  const pushAttribute = new THREE.InstancedBufferAttribute(pushData, 1);
  const push = instancedDynamicBufferAttribute<"float">(pushAttribute, "float");
  // How much the ceiling holds back, 0 → 1.
  const holding = uniform(0);

  // A ridge's lift stretches it from below; the ceiling allows each only the lift that brings its
  // top to the bar, and the knee rounds the corner so a ridge settles onto it.
  const h = arch.mul(0.62).add(0.38);
  const top = h.sub(1).mul(0.16).sub(0.22).add(h.mul(0.36));
  const headroom = float(CEILING).sub(top).div(top.add(0.5));
  const chirp = sin(norm.mul(TWO_PI.mul(2)).sub(U.bars.mul(TWO_PI.div(4)))).mul(
    mix(float(0.06), float(0.22), U.slice)
  );
  const lift = arch
    .mul(mix(float(0.18), float(0.46), U.open).add(U.hit.mul(0.22)))
    .add(chirp)
    .add(push);
  const gap = abs(headroom.sub(lift));
  const kept = min(lift, headroom).sub(
    log(exp(gap.div(-KNEE)).add(1)).mul(KNEE)
  );
  const pressed = max(lift.sub(headroom), 0);

  const lifted = (p: Node<"vec3">): Node<"vec3"> => {
    const ripple = cos(p.x.mul(8).add(U.time.mul(1.4)).add(norm.mul(TWO_PI)))
      .mul(U.chaos)
      .mul(0.03);
    return vec3(
      ripple,
      kept.mul(p.y.add(0.5)),
      sin(norm.mul(TWO_PI).add(U.formant.mul(TWO_PI))).mul(0.05)
    );
  };

  const mat = glassMaterial({
    film: [240, 760],
    color: 0xf6_ec_d4,
    metalness: 1,
    roughness: 0.15,
  });
  mat.positionNode = displace(lifted);
  mat.colorNode = mix(vec3(0.95), mix(cyan, amber, arch), 0.34);
  const tint = mix(cyan, amber, arch);
  mat.emissiveNode = tint
    .mul(abs(lifted(positionLocal).y).mul(0.55).add(0.03))
    .add(amber.mul(U.hit.mul(0.45)))
    .add(amber.mul(pressed.min(0.5).mul(1.6)));

  const ridgeGeo = solids.slab(0.082, 0.72, 0.34, {
    bevel: 4,
    radius: 0.034,
    segments: [1, 14, 4],
  });
  const ridges = new THREE.InstancedMesh(ridgeGeo, mat, RIDGE_COUNT);

  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const s = new THREE.Vector3();
  const v = new THREE.Vector3();
  const xs: number[] = [];
  const headrooms: number[] = [];
  const arches: number[] = [];
  for (let i = 0; i < RIDGE_COUNT; i += 1) {
    const t = i / (RIDGE_COUNT - 1);
    const envelope = Math.sin(t * Math.PI);
    const height = ridgeHeight(t);
    const ridgeTopY = ridgeTop(height);
    xs.push(ridgeX(t));
    arches.push(envelope);
    headrooms.push((CEILING - ridgeTopY) / (ridgeTopY + 0.5));
    v.set(ridgeX(t), ridgeY(height), (i % 2) * 0.04 - 0.02);
    s.set(1, height, 0.7 + 0.45 * envelope);
    m.compose(v, q, s);
    ridges.setMatrixAt(i, m);
  }

  // The ceiling: a machined bar with a light along each lower edge that fills with what it holds.
  const steel = glassMaterial({
    color: 0xc6_c4_cc,
    film: [260, 520],
    iridescence: 0.35,
    metalness: 1,
    roughness: 0.22,
  });
  steel.positionNode = deform(positionLocal);
  const bar = new THREE.Mesh(
    solids.slab(2.14, 0.05, 0.46, { radius: 0.016, segments: [24, 1, 4] }),
    steel
  );
  bar.position.y = 0.463;
  const pipe = lightPipe(
    accent.mul(float(0.7).add(U.hit.mul(0.85))).add(white.mul(holding.mul(1.1)))
  );
  const pipes = [-1, 1].map((side) => {
    const light = new THREE.Mesh(
      new THREE.CapsuleGeometry(0.016, 2.08, 6, 16, 24).rotateZ(Math.PI / 2),
      pipe
    );
    light.position.set(0, 0.452, side * 0.236);
    return light;
  });

  const capMat = glassMaterial({
    color: 0xf8_ee_d8,
    opacity: 0.42,
    roughness: 0.08,
    transparent: true,
  });
  capMat.positionNode = deform(positionLocal);
  capMat.emissiveNode = cyan
    .mul(float(0.28).add(U.hit.mul(0.55)))
    .add(mix(cyan, white, holding).mul(holding.mul(1.6)));
  const cap = new THREE.Mesh(solids.gem(0.05).scale(0.34, 0.15, 0.34), capMat);
  cap.position.y = 0.68;
  cap.rotation.y = Math.PI * 0.25;

  group.add(ridges, bar, ...pipes, cap);

  const up = new THREE.Vector3(0, 1, 0);
  const xAxis = new THREE.Vector3(1, 0, 0);
  const yaw = new THREE.Quaternion();
  const tilt = new THREE.Quaternion().setFromAxisAngle(xAxis, TILT);
  let azimuth = 0;
  ridges.onBeforeRender = (_renderer, _scene, camera) => {
    azimuth = Math.atan2(camera.position.x, camera.position.z);
  };

  const follower = followHand(hand, stage, id);
  const toGroup = new THREE.Quaternion();
  const point = new THREE.Vector3();
  const flick = new THREE.Vector3();
  const eye = new THREE.Vector3();
  let drive = 0;
  let handX = 0;
  let crestTurn = 0;

  // The lift the shader gives ridge i before the ceiling takes it.
  const liftOf = (i: number): number => {
    const t = i / (RIDGE_COUNT - 1);
    const chirpAt =
      Math.sin(t * Math.PI * 4 - (U.bars.value * Math.PI) / 2) *
      THREE.MathUtils.lerp(0.06, 0.22, U.slice.value);
    return (
      arches[i] *
        (THREE.MathUtils.lerp(0.18, 0.46, U.open.value) + U.hit.value * 0.22) +
      chirpAt +
      pushData[i]
    );
  };

  const stepDrive = (dt: number): void => {
    const now = follower.step();
    if (now.held || now.pressed) {
      handInGroup(hand, group, toGroup, point, flick, eye);
      handX = THREE.MathUtils.clamp(point.x, -SPAN / 2, SPAN / 2);
    }
    if (now.pressed) {
      drive = Math.max(drive, PRESS_DRIVE);
      follower.flash(0.12);
    }
    if (now.held) {
      const drag = hand.touch ? 0 : Math.max(0, hand.dragY) * DRAG_GAIN;
      const goal = Math.min(
        MAX_DRIVE,
        PRESS_DRIVE + HOLD_RATE * hand.held + drag
      );
      drive += (goal - drive) * (1 - Math.exp(-ATTACK * dt));
    } else {
      drive *= Math.exp(-dt / RELEASE_TAU);
    }
    if (now.hit) {
      handX = 0;
      drive = Math.max(drive, HIT_DRIVE);
      follower.flash(0.3);
    }
    if (drive < REST) {
      drive = 0;
    }
    let held = 0;
    for (let i = 0; i < RIDGE_COUNT; i += 1) {
      const off = (xs[i] - handX) / (SPREAD * SPAN);
      pushData[i] = drive * headrooms[i] * Math.exp(-off * off);
      held += Math.max(0, liftOf(i) - headrooms[i]);
    }
    pushAttribute.needsUpdate = true;
    holding.value = Math.min(1, held / HELD_FULL);
    crestTurn += dt * holding.value * 3;
    cap.rotation.y = Math.PI * 0.25 + crestTurn;
    cap.position.y = 0.68 + holding.value * 0.05;
  };

  return {
    busy: () => follower.holding() || drive > REST,
    update: (dt) => {
      yaw.setFromAxisAngle(up, azimuth + Math.sin(U.time.value * 0.21) * 0.2);
      group.quaternion.copy(yaw).multiply(tilt);
      stepDrive(dt);
    },
  };
};

export default horizon;
