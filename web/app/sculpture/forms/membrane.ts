// Strike Body: a tensioned drumhead over its shell, its Chladni standing waves rippling outwards.
// Formant sets the radial wavenumber, Slice the nodal diameters, Open the depth. A hand plays it as
// a hand drum: a press strikes the head where it lands, a ripple leaves the spot, and the head
// rings in a membrane's own modes, each as much as a strike there moves it. A centre hit booms in
// the fundamental, one off centre rings the modes with nodal diameters, and one on the rim cracks
// the hoop. A hand left on the head chokes it and dents it under the finger. The drum turns to
// keep its head toward the player as the camera goes round.

import type { Node, UniformNode } from "three/webgpu";

import { followHand, handInGroup } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const R = 1.2;
const LUGS = 10;
// A circular membrane's first six modes: m nodal diameters, ringing at the nth zero of J_m. Their
// ratios to the first are the plug-in's drumhead (modal.h, kDrumhead): 1, 1.594, 2.136, 2.296,
// 2.653, 2.918.
const MODES = [
  { m: 0, zero: 2.4048 },
  { m: 1, zero: 3.8317 },
  { m: 2, zero: 5.1356 },
  { m: 0, zero: 5.5201 },
  { m: 3, zero: 6.3802 },
  { m: 1, zero: 7.0156 },
] as const;
// J_m's power series to the 12th term holds 1e-5 over the head (x ≤ 7.02).
const BESSEL_TERMS = 13;
// The fundamental as the eye sees it, slowed from the drum's own; the rest keep their ratios.
const FUNDAMENTAL_HZ = 2.2;
// How long the fundamental rings (s); the higher a mode, the sooner it dies.
const RING_TAU = 0.9;
const MODE_GAIN = 0.2;
// While the head rings, its idle pattern quiets so the struck modes read, and comes back as they die.
const DUCK = 0.8;
const DUCK_FULL = 0.12;
// The stick's contact: a glint where it landed.
const CONTACT_WIDTH = 0.16;
const CONTACT_TAU = 0.12;
const STRIKE_POWER = 0.85;
const HIT_POWER = 1;
// A strike this far out lands on the hoop.
const RIM_FROM = 0.92;
const RIMSHOT_GAIN = 1.15;
// A hand left on the head chokes it, once the press has lasted past a slap.
const MUTE_FROM = 0.08;
const MUTE_FULL = 0.24;
const MUTE_TAU = 0.07;
const DENT_DEPTH = 0.06;
const DENT_WIDTH = 0.2;
// A strike's ripple: how fast it runs out, how wide and deep, and how soon it fades.
const RIPPLE_COUNT = 4;
const RIPPLE_SPEED = 2.2;
const RIPPLE_WIDTH = 0.07;
const RIPPLE_DEPTH = 0.06;
const RIPPLE_TAU = 0.3;
const RIPPLE_LIFE = 1;
const TILT = 0.95;
const SPIN_RATE = 0.12;
const REST = 1e-3;

const factorial = (n: number): number => (n <= 1 ? 1 : n * factorial(n - 1));

// J_m(x) = (x/2)^m Σ_k (−1)^k (x²/4)^k / (k! (m + k)!)
const besselSeries = (m: number): number[] =>
  Array.from(
    { length: BESSEL_TERMS },
    (_, k) => (-1) ** k / (factorial(k) * factorial(m + k))
  );

const besselAt = (m: number, x: number): number => {
  const series = besselSeries(m);
  const u = (x * x) / 4;
  let sum = 0;
  for (let k = series.length - 1; k >= 0; k -= 1) {
    sum = sum * u + series[k];
  }
  return sum * (x / 2) ** m;
};

// The most a mode moves anywhere on the head, so each one's amplitude is its tallest crest.
const modePeak = (m: number, zero: number): number => {
  let peak = 0;
  for (let i = 0; i <= 256; i += 1) {
    peak = Math.max(peak, Math.abs(besselAt(m, (zero * i) / 256)));
  }
  return peak;
};

// One component of a mode, rung as e^((−σ + iω)t): re is how far it stands now. A strike adds to
// im, so the head first gives way under the stick.
interface Oscillator {
  re: number;
  im: number;
}

const amplitude = (osc: Oscillator): number =>
  Math.abs(osc.re) + Math.abs(osc.im);
const settled = (u: UniformNode<"float">): boolean => u.value < REST;

const ring = (osc: Oscillator, fade: number, turn: number): void => {
  const c = Math.cos(turn) * fade;
  const s = Math.sin(turn) * fade;
  const { re, im } = osc;
  osc.re = re * c - im * s;
  osc.im = re * s + im * c;
};

const membrane: FormBuilder = ({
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
    Fn,
    float,
    vec3,
    mix,
    smoothstep,
    floor,
    sin,
    cos,
    abs,
    atan,
    exp,
    uniform,
    positionLocal,
    positionGeometry,
  } = TSL;
  const { deform, displace, glassMaterial, lightPipe } = helpers;
  const amber = vec3(1, 0.42, 0.16);
  const cyan = vec3(0.11, 0.91, 1);
  const flashWhite = vec3(1, 0.86, 0.62);

  const modes = MODES.map(({ m, zero }) => ({
    c: { im: 0, re: 0 },
    cosAmp: uniform(0),
    m,
    omega: (2 * Math.PI * FUNDAMENTAL_HZ * zero) / MODES[0].zero,
    peak: modePeak(m, zero),
    ratio: zero / MODES[0].zero,
    s: { im: 0, re: 0 },
    series: besselSeries(m),
    sinAmp: uniform(0),
    zero,
  }));
  const ripples = Array.from({ length: RIPPLE_COUNT }, () => ({
    age: uniform(RIPPLE_LIFE),
    at: uniform(new THREE.Vector2()),
    power: uniform(0),
  }));
  const dent = uniform(0);
  const dentAt = uniform(new THREE.Vector2());
  const rimFlash = uniform(0);
  const ringing = uniform(0);
  const contact = uniform(0);
  const contactAt = uniform(new THREE.Vector2());

  const besselNode = (
    series: readonly number[],
    m: number,
    x: Node<"float">
  ): Node<"float"> => {
    const u = x.mul(x).mul(0.25);
    let sum: Node<"float"> = float(series.at(-1) ?? 0);
    for (let k = series.length - 2; k >= 0; k -= 1) {
      sum = sum.mul(u).add(series[k]);
    }
    for (let k = 0; k < m; k += 1) {
      sum = sum.mul(x.mul(0.5));
    }
    return sum;
  };

  const idleAt = (p: Node<"vec3">): Node<"float"> => {
    const r = TSL.length(p.xz);
    const a = atan(p.z, p.x);
    const kr = mix(float(5.5), float(13.5), U.formant);
    const m = floor(mix(float(2), float(6), U.slice));
    const wave = cos(r.mul(kr).sub(U.time.mul(1.8))).mul(
      cos(a.mul(m).add(U.time.mul(0.35)))
    );
    const rimFade = float(1)
      .sub(smoothstep(R * 0.7, R, r))
      .mul(smoothstep(0, 0.42, r));
    return wave
      .mul(mix(float(0.05), float(0.17), U.open))
      .mul(rimFade)
      .mul(float(1).sub(ringing.mul(DUCK)));
  };

  const modesAt = (p: Node<"vec3">): Node<"float"> => {
    const r = TSL.length(p.xz);
    const a = atan(p.z, p.x);
    let sum: Node<"float"> = float(0);
    for (const mode of modes) {
      const shape = besselNode(mode.series, mode.m, r.mul(mode.zero / R)).mul(
        1 / mode.peak
      );
      const turn =
        mode.m === 0
          ? mode.cosAmp
          : mode.cosAmp
              .mul(cos(a.mul(mode.m)))
              .add(mode.sinAmp.mul(sin(a.mul(mode.m))));
      sum = sum.add(shape.mul(turn));
    }
    return sum;
  };

  // The rim is held by the hoop: what a strike or a hand does to the head dies away before it.
  const rimHold = (p: Node<"vec3">): Node<"float"> =>
    float(1).sub(smoothstep(R * 0.86, R, TSL.length(p.xz)));

  const rippleAt = (
    p: Node<"vec3">,
    ripple: (typeof ripples)[number]
  ): Node<"float"> => {
    const front = ripple.age.mul(RIPPLE_SPEED);
    const x = TSL.length(p.xz.sub(ripple.at)).sub(front).div(RIPPLE_WIDTH);
    const xx = x.mul(x);
    // A Ricker wavelet: a trough at the front between two low crests.
    const hat = float(1).sub(xx.mul(2)).mul(exp(xx.negate()));
    return hat
      .mul(ripple.power)
      .mul(exp(ripple.age.div(RIPPLE_TAU).negate()))
      .div(front.mul(2.5).add(1))
      .mul(-RIPPLE_DEPTH);
  };

  const ripplesAt = (p: Node<"vec3">): Node<"float"> => {
    let sum: Node<"float"> = float(0);
    for (const ripple of ripples) {
      sum = sum.add(rippleAt(p, ripple));
    }
    return sum.mul(rimHold(p));
  };

  const dentOf = (p: Node<"vec3">): Node<"float"> => {
    const d = TSL.length(p.xz.sub(dentAt)).div(DENT_WIDTH);
    return exp(d.mul(d).negate()).mul(dent).mul(-DENT_DEPTH).mul(rimHold(p));
  };

  const headAt = Fn(([p]: [Node<"vec3">]) =>
    idleAt(p).add(modesAt(p)).add(ripplesAt(p)).add(dentOf(p))
  );
  const ringingAt = Fn(([p]: [Node<"vec3">]) => ripplesAt(p).add(dentOf(p)));
  const contactOf = Fn(([p]: [Node<"vec3">]) => {
    const d = TSL.length(p.xz.sub(contactAt)).div(CONTACT_WIDTH);
    return exp(d.mul(d).negate()).mul(contact);
  });

  // A disc subdivided in rings as well as spokes, so the standing waves have vertices to move.
  // Its middle is a pinhole too small to see: an angle round the very centre has no value.
  const headGeo = new THREE.RingGeometry(0.002, R, 128, 40).rotateX(
    -Math.PI / 2
  );
  const headMat = glassMaterial({
    film: [220, 840],
    roughness: 0.16,
    side: THREE.DoubleSide,
  });
  headMat.positionNode = displace((p) => vec3(0, headAt(p), 0));
  headMat.emissiveNode = amber
    .mul(abs(headAt(positionGeometry)).mul(2.6))
    .add(cyan.mul(abs(ringingAt(positionGeometry)).mul(9)))
    .add(flashWhite.mul(contactOf(positionGeometry).mul(3)))
    .add(cyan.mul(U.hit.mul(0.5)));
  const head = new THREE.Mesh(headGeo, headMat);

  // The shell: a lacquered tube, turned in at its bearing edges.
  const shellMat = glassMaterial({
    color: 0x9a_a2_c8,
    film: [240, 620],
    metalness: 1,
    roughness: 0.2,
  });
  shellMat.positionNode = deform(positionLocal);
  const shell = new THREE.Mesh(
    solids.turned(
      [
        [R - 0.05, -0.5],
        [R - 0.015, -0.5],
        [R - 0.015, -0.03],
        [R - 0.05, -0.03],
        [R - 0.05, -0.5],
      ],
      { chamfer: 0.014, turns: 160 }
    ),
    shellMat
  );

  // The hoops that hold the heads down, a groove round each lit from inside, and the lugs whose
  // rods pull the hoops together.
  const steel = glassMaterial({
    color: 0x8c_90_a0,
    film: [240, 420],
    iridescence: 0.35,
    metalness: 1,
    roughness: 0.16,
  });
  steel.positionNode = deform(positionLocal);
  const hoopGeo = solids.turned(
    [
      [R - 0.01, -0.05],
      [R + 0.075, -0.05],
      [R + 0.075, -0.018],
      [R + 0.052, -0.006],
      [R + 0.052, 0.012],
      [R + 0.075, 0.024],
      [R + 0.075, 0.05],
      [R - 0.01, 0.05],
      [R - 0.01, -0.05],
    ],
    { chamfer: 0.008, turns: 192 }
  );
  const glowGeo = new THREE.TorusGeometry(R + 0.058, 0.014, 12, 256).rotateX(
    Math.PI / 2
  );
  const hoops = [
    { flash: rimFlash, y: 0.01 },
    { flash: float(0), y: -0.5 },
  ].flatMap(({ flash, y }) => {
    const hoop = new THREE.Mesh(hoopGeo, steel);
    const glow = new THREE.Mesh(
      glowGeo,
      lightPipe(
        amber
          .mul(float(0.7).add(U.hit.mul(0.8)))
          .add(flashWhite.mul(flash.mul(2.6)))
      )
    );
    hoop.position.y = y;
    glow.position.y = y;
    return [hoop, glow];
  });
  const lugs = new THREE.InstancedMesh(
    solids.merged([
      solids.slab(0.07, 0.2, 0.06, { bevel: 4, radius: 0.024 }),
      new THREE.CapsuleGeometry(0.013, 0.5, 4, 12).translate(0, 0, 0.032),
      new THREE.CapsuleGeometry(0.024, 0.03, 4, 16).translate(0, 0.262, 0.032),
      new THREE.CapsuleGeometry(0.024, 0.03, 4, 16).translate(0, -0.262, 0.032),
    ]),
    steel,
    LUGS
  );
  const lugAt = new THREE.Object3D();
  for (let n = 0; n < LUGS; n += 1) {
    lugAt.rotation.y = (n / LUGS) * Math.PI * 2;
    lugAt.position
      .set(0, -0.245, R + 0.012)
      .applyAxisAngle(lugAt.up, lugAt.rotation.y);
    lugAt.updateMatrix();
    lugs.setMatrixAt(n, lugAt.matrix);
  }
  group.add(head, shell, lugs, ...hoops);
  group.position.y = 0.1;
  group.rotation.x = TILT;
  const up = new THREE.Vector3(0, 1, 0);
  const tilt = new THREE.Quaternion().setFromAxisAngle(
    new THREE.Vector3(1, 0, 0),
    TILT
  );
  const yaw = new THREE.Quaternion();
  const spin = new THREE.Quaternion();
  let azimuth = 0;
  let spun = 0;
  head.onBeforeRender = (_renderer, _scene, camera) => {
    azimuth = Math.atan2(camera.position.x, camera.position.z);
  };

  const follower = followHand(hand, stage, id);
  const toGroup = new THREE.Quaternion();
  const point = new THREE.Vector3();
  const flick = new THREE.Vector3();
  const eye = new THREE.Vector3();
  const onHead = { x: 0, z: 0 };
  let mute = 0;
  let nextRipple = 0;

  // Where the hand meets the head (local y = 0), along the eye's line through the hand.
  const readHead = (): void => {
    handInGroup(hand, group, toGroup, point, flick, eye);
    const t = Math.abs(eye.y) > 0.12 ? -point.y / eye.y : 0;
    onHead.x = point.x + t * eye.x;
    onHead.z = point.z + t * eye.z;
  };

  const strike = (x: number, z: number, power: number): void => {
    let r = Math.hypot(x, z);
    const a = Math.atan2(z, x);
    let hit = power;
    if (r > RIM_FROM * R) {
      r = RIM_FROM * R;
      hit *= RIMSHOT_GAIN;
      rimFlash.value = 1;
    }
    for (const mode of modes) {
      const w =
        (hit * MODE_GAIN * besselAt(mode.m, (mode.zero * r) / R)) /
        (mode.peak * mode.ratio);
      mode.c.im += mode.m === 0 ? w : w * Math.cos(mode.m * a);
      mode.s.im += mode.m === 0 ? 0 : w * Math.sin(mode.m * a);
    }
    const ripple = ripples[nextRipple];
    nextRipple = (nextRipple + 1) % RIPPLE_COUNT;
    ripple.at.value.set(r * Math.cos(a), r * Math.sin(a));
    ripple.age.value = 0;
    ripple.power.value = hit;
    contactAt.value.copy(ripple.at.value);
    contact.value = hit;
    follower.flash(0.18 + 0.25 * hit);
  };

  const stepGesture = (dt: number): void => {
    const now = follower.step();
    if (now.pressed || now.held) {
      readHead();
    }
    if (now.pressed) {
      strike(onHead.x, onHead.z, STRIKE_POWER);
    }
    if (now.hit) {
      strike(R * 0.3 * Math.cos(0.5), R * 0.3 * Math.sin(0.5), HIT_POWER);
    }
    const goal = now.held
      ? THREE.MathUtils.smoothstep(hand.held, MUTE_FROM, MUTE_FULL)
      : 0;
    mute += (goal - mute) * (1 - Math.exp(-18 * dt));
    if (now.held) {
      const r = Math.hypot(onHead.x, onHead.z);
      const keep = r > 0.9 * R ? (0.9 * R) / r : 1;
      dentAt.value.set(onHead.x * keep, onHead.z * keep);
    }
    dent.value = mute;
  };

  const stepModes = (dt: number): void => {
    for (const mode of modes) {
      const sigma = mode.ratio ** 0.8 / RING_TAU + mute / MUTE_TAU;
      const fade = Math.exp(-sigma * dt);
      ring(mode.c, fade, mode.omega * dt);
      ring(mode.s, fade, mode.omega * dt);
      mode.cosAmp.value = mode.c.re;
      mode.sinAmp.value = mode.s.re;
    }
    for (const ripple of ripples) {
      ripple.age.value = Math.min(RIPPLE_LIFE, ripple.age.value + dt);
    }
    rimFlash.value *= Math.exp(-9 * dt);
    contact.value *= Math.exp(-dt / CONTACT_TAU);
    let energy = 0;
    for (const mode of modes) {
      energy += amplitude(mode.c) + amplitude(mode.s);
    }
    ringing.value = Math.min(1, energy / DUCK_FULL);
  };

  return {
    busy: () =>
      follower.holding() ||
      mute > REST ||
      !settled(rimFlash) ||
      !settled(contact) ||
      modes.some((mode) => amplitude(mode.c) + amplitude(mode.s) > REST) ||
      ripples.some((ripple) => ripple.age.value < RIPPLE_LIFE),
    update: (dt, moving) => {
      if (moving) {
        spun += dt * SPIN_RATE;
      }
      yaw.setFromAxisAngle(up, azimuth + Math.sin(U.time.value * 0.31) * 0.16);
      spin.setFromAxisAngle(up, spun);
      group.quaternion.copy(yaw).multiply(tilt).multiply(spin);
      stepGesture(dt);
      stepModes(dt);
    },
  };
};

export default membrane;
