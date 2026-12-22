// Kick Stencil: a phase-locked drive piston, stroking on the beat, ringed by damped zero-crossing shock
// rings that lift with each stroke. A hand plays it as a plunger: holding loads it, drawing it down
// and coiling the rings, dragging down draws it further, and letting go kicks. The piston slams up
// past rest and rings out, a shock ring leaves its base, and the ripple up its body falls from tight
// to wide as a kick's pitch does. How far it was loaded sets how hard; a tap is a small kick.

import type { Node } from "three/webgpu";

import { followHand } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const RING_COUNT = 5;
// Shock rings in flight at once: enough for a roll of taps.
const SHOCK_COUNT = 4;
const SHOCK_LIFE = 0.8;
const SHOCK_FROM = 0.7;
const SHOCK_TO = 1.9;
// Holding alone loads a mouse or pen this far; dragging down loads the rest. A finger's vertical
// drag scrolls the page, so holding loads it all the way.
const HOLD_SHARE = 0.65;
const HOLD_SECONDS = 0.55;
const PULL_GAIN = 0.75;
// The plunger: a stiff, lightly damped spring, so a kick overshoots and rings out.
const STROKE_K = 260;
const STROKE_C = 11;
// A kick's envelopes (s): how long it rings, and how fast its pitch falls.
const KICK_DECAY = 0.3;
const SWEEP_DECAY = 0.08;
const REST = 1e-3;
const SECTION_POINTS = 176;
const GROOVES = [0.38, 0.46, 0.54] as const;
const GROOVE_HALF = 0.016;
const GROOVE_DEPTH = 0.022;

const clamp01 = (v: number): number => Math.min(1, Math.max(0, v));

const piston: FormBuilder = ({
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
    Fn,
    float,
    vec3,
    mix,
    sin,
    max,
    min,
    sqrt,
    clamp,
    uniform,
    instanceIndex,
    positionLocal,
    TWO_PI,
  } = TSL;
  const { deform, displace, glassMaterial, lightPipe } = helpers;
  const emerald = vec3(0.24, 0.9, 0.63);
  const cyan = vec3(0.22, 0.91, 1);
  const amber = vec3(0.96, 0.65, 0.22);

  // The hand's plunger, written each frame: stroke is −1 drawn fully down and above 0 past rest;
  // load is how loaded it is; the kick's ripple has an amplitude, a frequency up the body that
  // falls with its pitch, and a phase that carries it upward.
  const stroke = uniform(0);
  const load = uniform(0);
  const tremble = uniform(0);
  const kickAmp = uniform(0);
  const kickFreq = uniform(4);
  const kickPhase = uniform(0);

  // The stroke is a few hundredths of the body's radius, so the vertex's normal stands for its
  // neighbours' along the finite differences. The radial terms scale p.xz rather than the normal
  // so the caps' rims move with the side they meet.
  const strokeAt = Fn(([p]: [Node<"vec3">, Node<"vec3">]) => {
    const yNorm = p.y.mul(1.5);
    // 0 at the base, 1 at the top; bell is 0 at both rims and 1 halfway.
    const rise = clamp(p.y.add(0.69).div(1.38), 0, 1);
    const bell = rise.mul(float(1).sub(rise)).mul(4);
    const pulse = sin(U.bars.mul(TWO_PI).sub(yNorm.mul(2.2)))
      .mul(0.06)
      .mul(U.open.add(0.35));
    const plunge = stroke.mul(rise).mul(0.34);
    const ripple = sin(
      yNorm.mul(mix(float(4), float(12), U.formant)).sub(U.time.mul(2.4))
    )
      .mul(0.035)
      .mul(U.slice.add(0.25));
    // Drawn down it barrels out; overshooting it thins.
    const bulge = max(stroke.negate(), 0)
      .mul(0.09)
      .sub(max(stroke, 0).mul(0.05))
      .add(tremble)
      .mul(bell);
    const kick = sin(yNorm.mul(kickFreq).sub(kickPhase))
      .mul(kickAmp)
      .mul(0.065)
      .mul(sqrt(bell));
    const radial = ripple.add(bulge).add(kick).mul(2);
    return vec3(p.x.mul(radial), pulse.add(plunge), p.z.mul(radial));
  });
  const coreMat = glassMaterial({
    film: [200, 860],
    metalness: 1,
    roughness: 0.13,
  });
  coreMat.positionNode = displace((p, n) => strokeAt(p, n));
  coreMat.emissiveNode = emerald.mul(
    float(0.04).add(U.hit.mul(0.5)).add(load.mul(0.35)).add(kickAmp.mul(0.9))
  );
  // The piston's section, up its outside: round at both rims, with three ring grooves near the
  // crown and points close enough together to carry the ripple.
  const section = new THREE.Path()
    .moveTo(0, -0.69)
    .lineTo(0.47, -0.69)
    .absarc(0.47, -0.62, 0.07, -Math.PI / 2, 0, false)
    .lineTo(0.48, 0.63)
    .absarc(0.42, 0.63, 0.06, 0, Math.PI / 2, false)
    .lineTo(0, 0.69)
    .getSpacedPoints(SECTION_POINTS);
  for (const point of section) {
    if (GROOVES.some((y) => Math.abs(point.y - y) < GROOVE_HALF)) {
      point.x -= GROOVE_DEPTH;
    }
  }
  const core = new THREE.Mesh(new THREE.LatheGeometry(section, 96), coreMat);

  const ri = instanceIndex.toFloat();
  const waveY = sin(U.bars.mul(TWO_PI).sub(ri.mul(0.85)))
    .mul(mix(float(0.06), float(0.24), U.open))
    .add(U.hit.mul(0.28).mul(float(1).sub(ri.div(float(RING_COUNT)))));
  // The rings coil down toward the base as it loads, tightening, and spring up after the kick.
  const coil = positionLocal.y
    .add(0.6)
    .mul(min(stroke, 0).mul(0.42))
    .add(
      max(stroke, 0)
        .mul(0.3)
        .mul(ri.add(1).div(float(RING_COUNT)))
    );
  const squeeze = float(1).sub(load.mul(0.14));
  const ringMat = lightPipe(
    mix(
      emerald,
      mix(cyan, amber, ri.div(float(RING_COUNT - 1))),
      float(0.55)
    ).mul(
      float(0.55).add(U.hit.mul(0.8)).add(load.mul(1.2)).add(kickAmp.mul(0.6))
    )
  );
  ringMat.positionNode = deform(
    positionLocal
      .mul(vec3(squeeze, 1, squeeze))
      .add(vec3(0, waveY.add(coil), 0))
  );
  const shockRings = new THREE.InstancedMesh(
    new THREE.TorusGeometry(1, 0.028, 16, 256),
    ringMat,
    RING_COUNT
  );
  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion().setFromEuler(
    new THREE.Euler(Math.PI * 0.5, 0, 0)
  );
  const s = new THREE.Vector3();
  const v = new THREE.Vector3();
  for (let j = 0; j < RING_COUNT; j += 1) {
    const r = 0.7 + j * 0.18;
    v.set(0, -0.44 + j * 0.22, 0);
    s.set(r, r, 1);
    m.compose(v, q, s);
    shockRings.setMatrixAt(j, m);
  }

  // A kick's shock ring: launched hot from the base, cooling as it widens and fades.
  const shockGeometry = new THREE.TorusGeometry(1, 0.016, 8, 192);
  const shocks = Array.from({ length: SHOCK_COUNT }, () => {
    const fade = uniform(0);
    const material = new THREE.MeshStandardNodeMaterial({
      depthWrite: false,
      metalness: 0,
      roughness: 1,
      transparent: true,
    });
    material.colorNode = vec3(0);
    // It leaves with the form when the reel moves on.
    material.emissiveNode = mix(cyan, emerald, fade).mul(fade).mul(2.4);
    material.opacityNode = fade;
    const mesh = new THREE.Mesh(shockGeometry, material);
    mesh.rotation.x = Math.PI * 0.5;
    mesh.position.y = -0.62;
    mesh.scale.set(SHOCK_FROM, SHOCK_FROM, 1);
    mesh.visible = false;
    group.add(mesh);
    return { age: SHOCK_LIFE, fade, mesh, power: 0 };
  });

  group.add(core, shockRings);
  group.rotation.x = 0.42;

  const follower = followHand(hand, stage, id);
  let loading = false;
  let charge = 0;
  let strokeX = 0;
  let strokeV = 0;
  let kickT = Number.POSITIVE_INFINITY;
  let kickPower = 0;
  let phase = 0;
  let clock = 0;
  let nextShock = 0;

  const fire = (power: number): void => {
    kickT = 0;
    kickPower = power;
    phase = 0;
    strokeV += 3 + power * 8;
    const shock = shocks[nextShock];
    nextShock = (nextShock + 1) % SHOCK_COUNT;
    shock.age = 0;
    shock.power = power;
    shock.mesh.visible = true;
    follower.flash(0.3 + power * 0.5);
  };

  const stepGesture = (): void => {
    const now = follower.step();
    if (now.pressed) {
      loading = true;
    }
    // The dock's Hit kicks it full.
    if (now.hit) {
      fire(1);
    }
    if (loading && !now.held) {
      loading = false;
      // Let go: kick. A press the page took for a scroll lets the plunger back without one.
      if (now.released) {
        fire(0.3 + 0.7 * charge);
      }
      charge = 0;
    }
  };

  const stepPlunger = (dt: number): void => {
    if (loading) {
      const share = hand.touch ? 1 : HOLD_SHARE;
      const pull = hand.touch ? 0 : Math.max(0, -hand.dragY) * PULL_GAIN;
      const goal = clamp01(
        share * (1 - Math.exp(-hand.held / HOLD_SECONDS)) + pull
      );
      charge += (goal - charge) * (1 - Math.exp(-14 * dt));
    }
    strokeV += (STROKE_K * (-charge - strokeX) - STROKE_C * strokeV) * dt;
    strokeX = Math.max(-1.2, Math.min(1.3, strokeX + strokeV * dt));
    clock += dt;
    stroke.value = strokeX;
    load.value = charge;
    tremble.value =
      Math.sin(clock * 90) *
      0.006 *
      THREE.MathUtils.smoothstep(charge, 0.55, 1);
  };

  const stepKick = (dt: number): void => {
    kickT += dt;
    const sweep = Math.exp(-kickT / SWEEP_DECAY);
    kickAmp.value = kickPower * Math.exp(-kickT / KICK_DECAY);
    kickFreq.value = 4 + 30 * sweep;
    phase += dt * (10 + 50 * sweep);
    kickPhase.value = phase;
    for (const shock of shocks) {
      if (shock.age < SHOCK_LIFE) {
        shock.age += dt;
        const u = Math.min(1, shock.age / SHOCK_LIFE);
        const r = THREE.MathUtils.lerp(SHOCK_FROM, SHOCK_TO, 1 - (1 - u) ** 3);
        shock.mesh.scale.set(r, r, 1);
        shock.fade.value = shock.power * (1 - u) ** 2;
        shock.mesh.visible = u < 1;
      }
    }
  };

  return {
    busy: () =>
      loading ||
      charge > REST ||
      Math.abs(strokeX) > REST ||
      Math.abs(strokeV) > REST ||
      kickAmp.value > REST ||
      shocks.some((shock) => shock.age < SHOCK_LIFE),
    update: (dt, moving) => {
      if (moving) {
        group.rotation.y += dt * 0.13;
      }
      stepGesture();
      stepPlunger(dt);
      stepKick(dt);
    },
  };
};

export default piston;
