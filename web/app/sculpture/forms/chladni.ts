// Vitrelith: a suspended incandescent cerise hyperbolic waveguide vibrating above a
// 2D Chladni standing-wave glass plate with ice-teal nodal ripples and an amber bridge ring.
// A hand plays the string: pressing takes hold of it where the hand is, dragging pulls it into a
// plucked string's triangle, and letting go plucks it. It rings as the sum of its harmonics, two
// corners running back and forth along it, the highest dying first, and the plate below rings in
// a Chladni figure that depends on where it was plucked: low near the middle, finer near an end.
// A tap is a light pluck; a finger, whose vertical drags scroll the page, pulls by holding.

import type { Node } from "three/webgpu";

import { followHand, handInGroup } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const PLATE_MODES = 8;
// The string hangs from x = ±SPAN in the group's xy plane.
const SPAN = 1.08;
const HARMONICS = 12;
// The fundamental as the eye sees it; the harmonics are its multiples, as a string's are.
const FUNDAMENTAL_HZ = 1.15;
// How long the fundamental rings (s); each harmonic above it dies sooner.
const RING_TAU = 2.4;
const HARMONIC_DAMPING = 0.4;
const MAX_PULL = 0.34;
const TAP_PULL = 0.13;
const HIT_PULL = -0.3;
const HIT_AT = 0.28;
// Where along the string a pull can take hold: not at the ends, where it is tied.
const HOLD_FROM = 0.07;
// A finger loads the pull by holding: this share of the most, this fast.
const TOUCH_PULL = 0.75;
const TOUCH_SECONDS = 0.45;
const FOLLOW_RATE = 24;
// While the string is pulled or ringing, its idle shimmer and the plate's drift quiet.
const QUIET_FULL = 0.12;
const QUIET_RATE = 14;
// The plate's figure for a pluck, (m, n) nodal lines, coarse at the middle and fine at the ends.
const PLATE_FIGURES = [
  [1, 2],
  [1, 3],
  [2, 3],
  [2, 4],
  [3, 4],
  [3, 5],
] as const;
const PLATE_HZ = 2.6;
const PLATE_TAU = 1.3;
const PLATE_GAIN = 0.14;
const REST = 1e-3;

const restHeight = (x: number): number => {
  const u = x / SPAN;
  return 0.52 - 0.54 * (1 - Math.cosh(u * 1.15) / Math.cosh(1.15));
};

// The harmonics of a string of unit length pulled to height h at β and let go from rest.
const pluckShape = (n: number, beta: number, h: number): number =>
  (2 * h * Math.sin(n * Math.PI * beta)) /
  (n * n * Math.PI * Math.PI * beta * (1 - beta));

const chladni: FormBuilder = ({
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
    sin,
    cos,
    abs,
    uniform,
    instanceIndex,
    positionLocal,
    TWO_PI,
  } = TSL;
  const { deform, displace, glassMaterial, lightPipe, strand, strandAt } =
    helpers;

  const cerise = vec3(0.96, 0.24, 0.58);
  const teal = vec3(0.18, 0.86, 0.82);
  const amber = vec3(0.98, 0.72, 0.22);

  // Each harmonic's height now, written each frame; quiet ducks the idle motion under a pluck.
  const harmonics = Array.from({ length: HARMONICS }, (_, k) => ({
    amp: uniform(0),
    n: k + 1,
    omega: 2 * Math.PI * FUNDAMENTAL_HZ * (k + 1),
    re: 0,
    im: 0,
  }));
  const quiet = uniform(0);
  const plateRing = uniform(0);
  const plateM = uniform(1);
  const plateN = uniform(2);

  // 2D Chladni standing-wave nodal plate: cos(m*pi*x)*cos(n*pi*z) - cos(n*pi*x)*cos(m*pi*z)
  const ripple = (p: Node<"vec3">): Node<"vec3"> => {
    const px = p.x.mul(3.2);
    const pz = p.z.mul(3.2);
    const phase = U.time.mul(1.6).add(U.bars.mul(TWO_PI.div(4)));
    const modeA = cos(px.mul(2).add(U.formant.mul(1.5)))
      .mul(cos(pz.mul(3)))
      .sub(cos(px.mul(3)).mul(cos(pz.mul(2).sub(U.slice.mul(1.5)))));
    const modeB = sin(px.mul(4).add(phase.mul(0.5))).mul(
      sin(pz.mul(3).sub(phase.mul(0.4)))
    );
    const amp = mix(float(0.06), float(0.18), U.open)
      .add(U.hit.mul(0.1))
      .mul(float(1).sub(quiet.mul(0.6)));
    // The figure a pluck rings, across the plate's own width.
    const kx = p.x.mul(Math.PI / 1.88);
    const kz = p.z.mul(Math.PI / 1.88);
    const figure = cos(kx.mul(plateM))
      .mul(cos(kz.mul(plateN)))
      .sub(cos(kx.mul(plateN)).mul(cos(kz.mul(plateM))));
    const yOff = mix(modeA, modeB, U.chaos).mul(amp).add(figure.mul(plateRing));
    return vec3(0, yOff.mul(0.62), 0);
  };

  const plateMat = glassMaterial({
    film: [220, 780],
    color: 0xd4_f8_f6,
    metalness: 1,
    roughness: 0.12,
  });
  plateMat.positionNode = displace(ripple);
  plateMat.emissiveNode = mix(teal, cerise, U.formant)
    .mul(abs(ripple(positionLocal).y).mul(1.6).add(0.03))
    .add(amber.mul(U.hit.mul(0.38)));

  const plate = new THREE.Mesh(
    solids
      .slab(1.88, 0.04, 1.88, {
        bevel: 4,
        radius: 0.018,
        segments: [72, 1, 72],
      })
      .translate(0, -0.34, 0),
    plateMat
  );

  // Suspended incandescent cerise hyperbolic string ribbon above the plate
  const pluckAt = (along: Node<"float">): Node<"float"> => {
    let sum: Node<"float"> = float(0);
    for (const harmonic of harmonics) {
      sum = sum.add(sin(along.mul(harmonic.n * Math.PI)).mul(harmonic.amp));
    }
    return sum;
  };
  const hang = (t: Node<"float">): Node<"vec3"> => {
    const x = t.mul(2).sub(1).mul(SPAN);
    const bend = x.mul(1.15 / SPAN);
    const rest = bend
      .exp()
      .add(bend.negate().exp())
      .mul(0.27 / Math.cosh(1.15))
      .sub(0.02);
    const env = float(1)
      .sub(x.mul(x).mul(0.857))
      .mul(quiet.mul(0.85).oneMinus());
    const vib = sin(x.mul(7.5).add(U.time.mul(6.4)).add(U.slice.mul(TWO_PI)))
      .mul(mix(float(0.05), float(0.19), U.open).add(U.hit.mul(0.14)))
      .mul(env);
    const lateral = cos(x.mul(5.2).sub(U.time.mul(4.2)))
      .mul(mix(float(0.02), float(0.1), U.chaos))
      .mul(env);
    return vec3(x, rest.add(vib).add(pluckAt(t)), lateral);
  };
  const stringMat = lightPipe(
    cerise
      .mul(
        float(0.8)
          .add(U.hit.mul(0.85))
          .add(abs(pluckAt(strandAt)).mul(6))
      )
      .add(amber.mul(U.formant.mul(0.25)))
  );
  stringMat.positionNode = strand(hang, () => float(0.034), [0, 0, 1]);
  // The pegs it is tied to.
  const peg = glassMaterial({ color: 0xf6_d9_a8, film: [260, 520] });
  peg.positionNode = deform(positionLocal);
  const pegGeo = solids
    .turned(
      [
        [0, -0.06],
        [0.075, -0.06],
        [0.075, -0.035],
        [0.045, -0.015],
        [0.045, 0.015],
        [0.075, 0.035],
        [0.075, 0.06],
        [0, 0.06],
      ],
      { chamfer: 0.009, turns: 48 }
    )
    .rotateZ(Math.PI / 2);
  const pegs = [-1, 1].map((side) => {
    const mesh = new THREE.Mesh(pegGeo, peg);
    mesh.position.set(side * SPAN, restHeight(SPAN), 0);
    return mesh;
  });
  const stringMesh = new THREE.Mesh(
    solids.strand({ reach: 1.2, segments: 160 }),
    stringMat
  );

  // Coupled modal resonator columns rising beneath the hanging arc
  const idx = instanceIndex.toFloat();
  const norm = idx.div(PLATE_MODES - 1);
  const colDisplace = Fn(() => {
    const pulse = sin(
      norm.mul(TWO_PI.mul(2)).add(U.time.mul(2.4)).add(U.bars.mul(TWO_PI))
    )
      .mul(mix(float(0.04), float(0.16), U.slice))
      .add(U.hit.mul(0.12));
    return vec3(float(0), pulse, float(0));
  })();

  const colMat = glassMaterial({
    color: 0xf8_d8_ea,
    roughness: 0.16,
  });
  colMat.positionNode = deform(positionLocal.add(colDisplace));
  colMat.emissiveNode = mix(cerise, teal, norm).mul(
    float(0.1).add(abs(colDisplace.y).mul(1.6))
  );

  const colGeo = new THREE.CapsuleGeometry(0.03, 0.36, 8, 24);
  const columns = new THREE.InstancedMesh(colGeo, colMat, PLATE_MODES);
  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const sc = new THREE.Vector3();
  const tr = new THREE.Vector3();
  for (let i = 0; i < PLATE_MODES; i += 1) {
    const angle = (i / PLATE_MODES) * Math.PI * 2;
    const radius = 0.66;
    const heightScale = 0.65 + 0.55 * Math.abs(Math.cos(angle * 2));
    tr.set(Math.cos(angle) * radius, -0.08, Math.sin(angle) * radius);
    sc.set(1, heightScale, 1);
    m.compose(tr, q, sc);
    columns.setMatrixAt(i, m);
  }

  // Orbiting liquid-amber bridge resonance halo
  const halo = new THREE.Mesh(
    new THREE.TorusGeometry(1.16, 0.02, 16, 192),
    lightPipe(amber.mul(float(0.5).add(U.open.mul(0.45))))
  );
  halo.rotation.order = "YXZ";
  halo.rotation.set(Math.PI * 0.46, 0.18, 0);

  group.add(plate, stringMesh, ...pegs, columns, halo);
  let azimuth = 0;
  stringMesh.onBeforeRender = (_renderer, _scene, camera) => {
    azimuth = Math.atan2(camera.position.x, camera.position.z);
  };

  const follower = followHand(hand, stage, id);
  const toGroup = new THREE.Quaternion();
  const point = new THREE.Vector3();
  const flick = new THREE.Vector3();
  const eye = new THREE.Vector3();
  let holding = false;
  let beta = 0.5;
  let pull = 0;
  let plateAmp = 0;
  let platePhase = 0;

  // Where the hand meets the string's plane: how far along, and how far above or below it hangs.
  const readString = (): { readonly at: number; readonly off: number } => {
    handInGroup(hand, group, toGroup, point, flick, eye);
    const t = Math.abs(eye.z) > 0.2 ? -point.z / eye.z : 0;
    const x = point.x + t * eye.x;
    const y = point.y + t * eye.y;
    const at = THREE.MathUtils.clamp(
      (x + SPAN) / (2 * SPAN),
      HOLD_FROM,
      1 - HOLD_FROM
    );
    return { at, off: y - restHeight(at * 2 * SPAN - SPAN) };
  };

  const shape = (at: number, h: number): void => {
    for (const harmonic of harmonics) {
      harmonic.re = pluckShape(harmonic.n, at, h);
      harmonic.im = 0;
    }
  };

  const release = (at: number, h: number): void => {
    shape(at, h);
    const figure =
      PLATE_FIGURES[
        Math.min(
          PLATE_FIGURES.length - 1,
          Math.floor(Math.abs(at - 0.5) * 2 * PLATE_FIGURES.length)
        )
      ];
    const [lines, crossings] = figure;
    plateM.value = lines;
    plateN.value = crossings;
    plateAmp = (PLATE_GAIN * Math.abs(h)) / MAX_PULL;
    platePhase = 0;
    follower.flash(0.15 + (0.35 * Math.abs(h)) / MAX_PULL);
  };

  const stepHold = (dt: number): void => {
    const { at, off } = readString();
    const goal = hand.touch
      ? Math.sign(off || -1) *
        MAX_PULL *
        TOUCH_PULL *
        (1 - Math.exp(-hand.held / TOUCH_SECONDS))
      : THREE.MathUtils.clamp(off, -MAX_PULL, MAX_PULL);
    const follow = 1 - Math.exp(-FOLLOW_RATE * dt);
    beta += (at - beta) * follow;
    pull += (goal - pull) * follow;
    shape(beta, pull);
  };

  const stepGesture = (dt: number): void => {
    const now = follower.step();
    if (now.pressed) {
      holding = true;
      const { at } = readString();
      beta = at;
      pull = 0;
    }
    if (holding && now.held) {
      stepHold(dt);
    }
    if (holding && !now.held) {
      holding = false;
      if (now.released) {
        const h =
          Math.abs(pull) < TAP_PULL ? Math.sign(pull || -1) * TAP_PULL : pull;
        release(beta, h);
      }
      pull = 0;
    }
    if (now.hit) {
      release(HIT_AT, HIT_PULL);
    }
  };

  const stepRing = (dt: number): void => {
    let energy = 0;
    for (const harmonic of harmonics) {
      if (!holding) {
        const sigma = (1 + HARMONIC_DAMPING * (harmonic.n - 1)) / RING_TAU;
        const fade = Math.exp(-sigma * dt);
        const c = Math.cos(harmonic.omega * dt) * fade;
        const s = Math.sin(harmonic.omega * dt) * fade;
        const { re, im } = harmonic;
        harmonic.re = re * c - im * s;
        harmonic.im = re * s + im * c;
      }
      harmonic.amp.value = harmonic.re;
      energy += Math.abs(harmonic.re) + Math.abs(harmonic.im);
    }
    const hush = holding ? 1 : Math.min(1, energy / QUIET_FULL);
    quiet.value += (hush - quiet.value) * (1 - Math.exp(-QUIET_RATE * dt));
    plateAmp *= Math.exp(-dt / PLATE_TAU);
    platePhase += dt * 2 * Math.PI * PLATE_HZ;
    plateRing.value = plateAmp * Math.cos(platePhase);
  };

  const energyLeft = (): boolean =>
    harmonics.some(
      (harmonic) => Math.abs(harmonic.re) + Math.abs(harmonic.im) > REST
    );

  return {
    busy: () =>
      holding || plateAmp > REST || quiet.value > REST || energyLeft(),
    update: (dt, moving) => {
      if (moving) {
        halo.rotation.y += dt * 0.42;
        columns.rotation.y -= dt * 0.24;
      }
      group.rotation.y = azimuth + Math.sin(U.time.value * 0.29) * 0.18;
      stepGesture(dt);
      stepRing(dt);
    },
  };
};

export default chladni;
