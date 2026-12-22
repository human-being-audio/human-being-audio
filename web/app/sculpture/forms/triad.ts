// Backplane: the three parts its splitter takes a sound apart into, Sines, Transients and Noise, held
// in a triangle. Open spreads them, Slice sharpens the transients' spikes, Chaos stirs the noise;
// a hit pulls all three back into one sound. A hand works the parts as the plug-in's lanes: drag one
// out of the triangle to solo it, growing and glowing while the other two shrink back; let go and
// it springs home. A tap fuses all three into one sound, which splits apart again past where they
// were before they settle.

import type { Node, Vector3 } from "three/webgpu";

import { acrossEyeSq, followHand, handInGroup } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

// How far a part can be dragged from its place, how hard the hand holds it, and the spring that
// takes it home: stiffness (1/s²) and damping (1/s), loose enough to wobble.
const PULL_MAX = 0.6;
const HOLD_FOLLOW = 18;
const SPRING = 34;
const DAMPING = 3.2;
// A soloed part grows by this much and the others shrink by this much; how quickly a solo comes
// in and fades.
const SOLO_GROW = 0.25;
const SOLO_SHRINK = 0.3;
const SOLO_RISE = 8;
const SOLO_GLOW = 0.6;
const SOLO_FALL = 3;
// A fuse: the kick that pulls the parts to the middle (most of the way), the spring that splits
// them again (Hz) and its damping ratio, under 1 so they fly past their places before settling.
const FUSE_KICK = 9.8;
const FUSE_HZ = 1.1;
const FUSE_DAMPING = 0.3;
const FUSE_GLOW = 0.7;
const MIN_SPREAD = 0.03;
// The hand meets the triangle's plane along the eye unless the plane is this close to edge-on.
const MIN_FACING = 0.15;
const STEP = 1 / 120;
const REST = 1e-3;

const triad: FormBuilder = ({
  THREE,
  TSL,
  U,
  stage,
  hand,
  id,
  group,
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
    mx_noise_float,
    mx_noise_vec3,
    uniform,
  } = TSL;
  const { deform, displace, glassMaterial, lightPipe } = helpers;
  const cyan = vec3(0.22, 0.91, 1);
  const magenta = vec3(1, 0.36, 0.74);
  const amber = vec3(1, 0.7, 0.24);
  // How soloed each part is, and how fused all three are.
  const solo = [uniform(0), uniform(0), uniform(0)] as const;
  const fused = uniform(0);

  // Sines: a smooth body rippling with a single standing wave.
  const sineMat = glassMaterial({
    film: [220, 760],
    metalness: 1,
    roughness: 0.1,
  });
  const sine = displace((p) =>
    TSL.normalize(p).mul(
      sin(
        p.y.mul(mix(float(10), float(26), U.formant)).sub(U.time.mul(2.4))
      ).mul(mix(float(0.012), float(0.032), U.open))
    )
  );
  sineMat.positionNode = sine;
  sineMat.colorNode = mix(vec3(0.95), cyan, 0.35);
  sineMat.emissiveNode = cyan.mul(
    float(0.08)
      .add(U.hit.mul(0.6))
      .add(solo[0].mul(SOLO_GLOW))
      .add(fused.mul(FUSE_GLOW))
  );
  const sines = new THREE.Mesh(new THREE.SphereGeometry(0.34, 96, 64), sineMat);

  // Transients: spikes that punch out on every beat.
  const beat = exp(fract(U.bars.mul(4)).mul(-7));
  const punch = mix(float(0.24), float(0.5), U.slice).mul(
    float(0.55).add(beat.mul(0.45)).add(U.hit.mul(0.5))
  );
  const spikeAt = (p: Node<"vec3">): Node<"float"> =>
    pow(clamp(mx_noise_float(TSL.normalize(p).mul(5.2)), 0, 1), float(1.9)).mul(
      punch
    );
  const spike = spikeAt(positionGeometry);
  const urchinMat = glassMaterial({
    color: 0xf0_dd_e8,
    metalness: 1,
    roughness: 0.14,
  });
  urchinMat.positionNode = displace((p) => TSL.normalize(p).mul(spikeAt(p)));
  urchinMat.colorNode = mix(vec3(0.95), magenta, 0.45);
  urchinMat.emissiveNode = magenta.mul(
    spike
      .mul(2.2)
      .add(beat.mul(0.06))
      .add(solo[1].mul(SOLO_GLOW))
      .add(fused.mul(FUSE_GLOW))
  );
  const transients = new THREE.Mesh(
    new THREE.SphereGeometry(0.26, 144, 96),
    urchinMat
  );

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
    color: 0xe0_a8_48,
    flatShading: true,
    metalness: 1,
    roughness: 0.22,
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
  grainMat.emissiveNode = amber.mul(
    float(0.05)
      .add(twinkle.mul(1.2))
      .add(solo[2].mul(SOLO_GLOW))
      .add(fused.mul(FUSE_GLOW))
  );
  const noise = new THREE.InstancedMesh(
    new THREE.OctahedronGeometry(0.021),
    grainMat,
    GRAINS
  );
  noise.frustumCulled = false;

  const bodies = [sines, transients, noise] as const;
  const orbit = new THREE.Group();
  const rest = [Math.PI / 2, (Math.PI * 7) / 6, (Math.PI * 11) / 6] as const;
  const ring = new THREE.Mesh(
    new THREE.TorusGeometry(1, 0.014, 12, 256),
    lightPipe(mix(cyan, amber, step(0, TSL.positionLocal.x)).mul(0.6))
  );
  orbit.add(...bodies, ring);
  group.add(orbit);
  group.rotation.x = 0.16;

  const follower = followHand(hand, stage, id);
  const toGroup = new THREE.Quaternion();
  const toOrbit = new THREE.Quaternion();
  const point = new THREE.Vector3();
  const flick = new THREE.Vector3();
  const eye = new THREE.Vector3();
  const goal = new THREE.Vector3();
  // Where the press met the triangle's plane, and each part's pull from its place and speed, in
  // the orbit's own frame.
  const pressedAt = new THREE.Vector3();
  const pull = bodies.map(() => new THREE.Vector3());
  const speed = bodies.map(() => new THREE.Vector3());
  const fuseOmega = 2 * Math.PI * FUSE_HZ;
  let held = 0;
  let fuse = 0;
  let fuseSpeed = 0;

  // The hand in the orbit's frame, met with the triangle's plane along the eye.
  const handOnPlane = (out: Vector3): Vector3 => {
    handInGroup(hand, group, toGroup, point, flick, eye);
    toOrbit.copy(orbit.quaternion).invert();
    point.applyQuaternion(toOrbit);
    eye.applyQuaternion(toOrbit);
    const along = Math.abs(eye.z) > MIN_FACING ? -point.z / eye.z : 0;
    return out.copy(point).addScaledVector(eye, along);
  };

  // The part nearest the hand across the eye's line.
  const pick = (): number => {
    let nearest = Infinity;
    let picked = 0;
    for (const [k, body] of bodies.entries()) {
      const d = acrossEyeSq(body.position, point, eye);
      if (d < nearest) {
        nearest = d;
        picked = k;
      }
    }
    return picked;
  };

  // A held part follows the hand's drag since the press; any other springs home.
  const movePart = (k: number, holding: boolean, dt: number): void => {
    const at = pull[k];
    if (holding) {
      handOnPlane(goal).sub(pressedAt);
      if (goal.length() > PULL_MAX) {
        goal.setLength(PULL_MAX);
      }
      const follow = 1 - Math.exp(-HOLD_FOLLOW * dt);
      speed[k]
        .copy(goal)
        .sub(at)
        .multiplyScalar(follow / Math.max(dt, 1e-4));
      at.lerp(goal, follow);
      return;
    }
    if (at.lengthSq() === 0 && speed[k].lengthSq() === 0) {
      return;
    }
    for (let left = dt; left > 0; left -= STEP) {
      const tick = Math.min(STEP, left);
      speed[k].addScaledVector(at, -SPRING * tick);
      speed[k].multiplyScalar(Math.exp(-DAMPING * tick));
      at.addScaledVector(speed[k], tick);
    }
    if (at.lengthSq() < REST * REST && speed[k].lengthSq() < REST * REST) {
      at.set(0, 0, 0);
      speed[k].set(0, 0, 0);
    }
  };

  const soloPart = (k: number, holding: boolean, dt: number): void => {
    const lift = solo[k];
    const rate = holding ? SOLO_RISE : SOLO_FALL;
    lift.value += ((holding ? 1 : 0) - lift.value) * (1 - Math.exp(-rate * dt));
    if (!holding && lift.value < REST) {
      lift.value = 0;
    }
  };

  const stepFuse = (dt: number): void => {
    for (let left = dt; left > 0; left -= STEP) {
      const tick = Math.min(STEP, left);
      fuseSpeed -=
        (fuseOmega * fuseOmega * fuse +
          2 * FUSE_DAMPING * fuseOmega * fuseSpeed) *
        tick;
      fuse += fuseSpeed * tick;
    }
    if (Math.abs(fuse) < REST && Math.abs(fuseSpeed) < REST) {
      fuse = 0;
      fuseSpeed = 0;
    }
    fused.value = Math.max(0, fuse);
  };

  const play = (dt: number): void => {
    const now = follower.step();
    if (now.pressed) {
      handOnPlane(pressedAt);
      held = pick();
    }
    if (now.tapped || now.hit) {
      fuseSpeed += FUSE_KICK;
    }
    for (let k = 0; k < bodies.length; k += 1) {
      const holding = now.held && k === held;
      movePart(k, holding, dt);
      soloPart(k, holding, dt);
    }
    stepFuse(dt);
  };

  return {
    busy: () =>
      follower.holding() ||
      fuse !== 0 ||
      pull.some((at, k) => at.lengthSq() > 0 || speed[k].lengthSq() > 0) ||
      solo.some((lift) => lift.value > 0),
    update: (dt, moving) => {
      if (moving) {
        orbit.rotation.z += dt * 0.16;
      }
      play(dt);
      const R =
        (0.5 + 0.32 * U.open.value) *
        (1 - 0.55 * U.hit.value) *
        Math.max(MIN_SPREAD, 1 - fuse);
      for (const [k, body] of bodies.entries()) {
        body.position
          .set(Math.cos(rest[k]) * R, Math.sin(rest[k]) * R, 0)
          .add(pull[k]);
        const others = Math.max(
          ...solo.filter((_, j) => j !== k).map((lift) => lift.value)
        );
        body.scale.setScalar(
          1 + SOLO_GROW * solo[k].value - SOLO_SHRINK * others
        );
      }
      ring.scale.setScalar(R);
    },
  };
};

export default triad;
