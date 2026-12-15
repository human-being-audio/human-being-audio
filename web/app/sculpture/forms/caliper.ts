// Kymogram: a caliper drawn in light. A long engraved glass beam carries the main scale and a fixed
// jaw; the vernier slider, ruled ten divisions to nine of the main scale's, glides beneath it in
// time with the bars and carries the second jaw. Between the jaws a captured waveform loop glows,
// packed tighter by Slice and swelling with Open, over the faint sample-and-hold staircase a
// converter makes of it.

import type { Node } from "three/webgpu";

import type { FormBuilder } from "./index.ts";

const BEAM_LENGTH = 2.34;
const BEAM_Y = 0.3;
const BEAM_H = 0.17;
// Where the main scale meets the vernier scale: the beam's lower edge.
const EDGE_Y = BEAM_Y - BEAM_H / 2;
const SLIDER_H = 0.13;
const JAW_W = 0.1;
const JAW_BOTTOM = -0.42;
const FIXED_JAW_X = -1.02;
// The sliding jaw at rest; the slider's body runs right from it.
const SLIDE_JAW_X = -0.32;
const SLIDE_HOME = 0.14;
const SLIDE_TRAVEL = 0.34;
const MAIN_TICKS = 27;
const MAIN_ZERO = -1;
const TICK_PITCH = 0.08;
const VERNIER_TICKS = 11;
const VERNIER_PITCH = TICK_PITCH * 0.9;
const VERNIER_ZERO = SLIDE_JAW_X + 0.04;
const WAVE_SEGMENTS = 96;
const STAIR_STEPS = 16;
const WAVE_Y = -0.15;
const TWO_PI_RAD = Math.PI * 2;
const FOLLOW_SECONDS = 2.5;

// [x, y, z, width, height, depth]
type Block = readonly [number, number, number, number, number, number];

// Beam, slider and the two jaws: odd ones ride the slider.
const BODY: readonly Block[] = [
  [0, BEAM_Y, 0, BEAM_LENGTH, BEAM_H, 0.07],
  [SLIDE_JAW_X + 0.4, EDGE_Y - SLIDER_H / 2, 0.005, 0.86, SLIDER_H, 0.08],
  [FIXED_JAW_X, (BEAM_Y + JAW_BOTTOM) / 2, 0, JAW_W, BEAM_Y - JAW_BOTTOM, 0.07],
  [
    SLIDE_JAW_X,
    (EDGE_Y - SLIDER_H / 2 + JAW_BOTTOM) / 2,
    0.005,
    JAW_W,
    EDGE_Y - SLIDER_H / 2 - JAW_BOTTOM,
    0.08,
  ],
];

const caliper: FormBuilder = ({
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
    sin,
    abs,
    exp,
    fract,
    floor,
    step,
    smoothstep,
    instanceIndex,
    positionLocal,
    TWO_PI,
  } = TSL;
  const { deform, printIn, filmThickness, glassMaterial, wireMaterial } =
    helpers;

  const sapphire = vec3(0.24, 0.42, 1);
  const ice = vec3(0.84, 0.92, 1);
  const idx = instanceIndex.toFloat();

  // The slider's offset along the beam: a four-bar glide, nudged by a hit.
  const slide = sin(U.bars.mul(TWO_PI.div(4)))
    .mul(SLIDE_TRAVEL)
    .add(SLIDE_HOME)
    .add(U.hit.mul(0.04));
  const gapA = float(FIXED_JAW_X + JAW_W / 2);
  const gapB = slide.add(SLIDE_JAW_X - JAW_W / 2);
  const height = mix(float(0.06), float(0.13), U.open);

  // The captured loop at t across the gap. The jaws are a window on the wave, so its wavelength
  // holds as they close and fewer cycles fit; Slice packs them tighter, Formant adds a third
  // harmonic, Chaos a drifting second, and both ends taper into the jaws like a crossfaded seam.
  const waveAt = Fn(([t]: [Node<"float">]) => {
    const cycles = gapB.sub(gapA).mul(mix(float(2.6), float(6.5), U.slice));
    const ph = t.mul(cycles).mul(TWO_PI).add(U.time.mul(0.9));
    const shape = sin(ph)
      .add(sin(ph.mul(3)).mul(U.formant.mul(0.45)))
      .add(sin(ph.mul(2).add(U.time.mul(3))).mul(U.chaos.mul(0.35)));
    const taper = smoothstep(0, 0.12, t).mul(
      float(1).sub(smoothstep(0.88, 1, t))
    );
    return shape.mul(taper).mul(height);
  });

  const bodyPos = deform(
    positionLocal.add(vec3(slide.mul(fract(idx.mul(0.5)).mul(2)), 0, 0))
  );
  const bodyMat = glassMaterial({
    color: 0xdc_e6_ff,
    flatShading: true,
    roughness: 0.1,
  });
  bodyMat.positionNode = bodyPos;
  bodyMat.iridescenceThicknessNode = filmThickness(220, 760);
  const bodySeam = printIn(bodyMat, solid);
  bodyMat.emissiveNode = sapphire
    .mul(float(0.08).add(U.hit.mul(0.3)))
    .add(accent.mul(bodySeam.mul(1.6)));
  const body = new THREE.InstancedMesh(
    new THREE.BoxGeometry(1, 1, 1, 2, 2, 1),
    bodyMat,
    BODY.length
  );
  const bodyWire = new THREE.InstancedMesh(
    new THREE.BoxGeometry(1, 1, 1, 1, 1, 1),
    wireMaterial(sapphire, wireOpacity),
    BODY.length
  );
  bodyWire.material.positionNode = bodyPos;

  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const s = new THREE.Vector3();
  const v = new THREE.Vector3();
  for (const [i, [x, y, z, w, h, d]] of BODY.entries()) {
    m.compose(v.set(x, y, z), q, s.set(w, h, d));
    body.setMatrixAt(i, m);
  }
  bodyWire.instanceMatrix = body.instanceMatrix;

  // The engraved ticks: the main scale's rising from the beam's lower edge, the vernier's hanging
  // from the slider's upper edge. The vernier tick that lines up with a main tick is the
  // reading, and lights.
  const sliding = step(MAIN_TICKS - 0.5, idx);
  const tickPos = deform(positionLocal.add(vec3(slide.mul(sliding), 0, 0)));
  const tickMat = new THREE.MeshStandardNodeMaterial({
    color: 0x0c_10_1c,
    metalness: 0.4,
    roughness: 0.3,
  });
  tickMat.positionNode = tickPos;
  const vernierX = idx
    .sub(MAIN_TICKS)
    .mul(VERNIER_PITCH)
    .add(slide)
    .add(VERNIER_ZERO);
  const offGrid = abs(
    fract(vernierX.sub(MAIN_ZERO).div(TICK_PITCH).add(0.5)).sub(0.5)
  ).mul(TICK_PITCH);
  const reading = exp(offGrid.div(0.005).pow(2).negate()).mul(sliding);
  tickMat.emissiveNode = mix(ice.mul(0.75), sapphire.mul(1.1), sliding)
    .mul(float(0.55).add(U.hit.mul(0.5)))
    .add(ice.mul(reading.mul(1.6)))
    .add(accent.mul(printIn(tickMat, solid).mul(1.4)));
  const ticks = new THREE.InstancedMesh(
    new THREE.BoxGeometry(0.008, 1, 0.012),
    tickMat,
    MAIN_TICKS + VERNIER_TICKS
  );
  for (let i = 0; i < MAIN_TICKS; i += 1) {
    const h = i % 5 === 0 ? 0.075 : 0.042;
    v.set(MAIN_ZERO + i * TICK_PITCH, EDGE_Y + 0.004 + h / 2, 0.041);
    m.compose(v, q, s.set(1, h, 1));
    ticks.setMatrixAt(i, m);
  }
  for (let j = 0; j < VERNIER_TICKS; j += 1) {
    const h = j % 5 === 0 ? 0.07 : 0.045;
    v.set(VERNIER_ZERO + j * VERNIER_PITCH, EDGE_Y - 0.004 - h / 2, 0.051);
    m.compose(v, q, s.set(1, h, 1));
    ticks.setMatrixAt(MAIN_TICKS + j, m);
  }

  // The captured loop: a ribbon of light across the gap between the jaws, one segment per
  // instance laid from one point of the wave to the next.
  const loopAt = (t: Node<"float">): Node<"vec3"> =>
    vec3(mix(gapA, gapB, t), waveAt(t).add(WAVE_Y), 0.03);
  const from = loopAt(idx.div(WAVE_SEGMENTS));
  const to = loopAt(idx.add(1).div(WAVE_SEGMENTS));
  const along = to.sub(from);
  const across = vec3(along.y.negate(), along.x, 0).normalize();
  const loopMat = new THREE.MeshStandardNodeMaterial({
    color: 0x05_07_10,
    metalness: 0,
    roughness: 0.6,
  });
  loopMat.positionNode = deform(
    mix(from, to, positionLocal.x.add(0.5))
      .add(across.mul(positionLocal.y))
      .add(vec3(0, 0, positionLocal.z))
  );
  const crest = abs(from.y.sub(WAVE_Y)).div(height).clamp(0, 1);
  loopMat.emissiveNode = mix(sapphire, ice, crest)
    .mul(float(1.5).add(U.hit.mul(1.2)))
    .add(accent.mul(printIn(loopMat, solid).mul(1.4)));
  const loop = new THREE.InstancedMesh(
    new THREE.BoxGeometry(1, 0.016, 0.016),
    loopMat,
    WAVE_SEGMENTS
  );

  // The converter's sample-and-hold of the same loop: held, quantised treads behind it, coarser
  // with Chaos.
  const stepT = idx.add(0.5).div(STAIR_STEPS);
  const levels = mix(float(7), float(3), U.chaos);
  const held = floor(waveAt(stepT).div(height).mul(levels).add(0.5))
    .div(levels)
    .mul(height);
  const tread = gapB.sub(gapA).div(STAIR_STEPS);
  const stairMat = new THREE.MeshStandardNodeMaterial({
    color: 0x06_08_12,
    metalness: 0,
    roughness: 0.8,
  });
  stairMat.positionNode = deform(
    vec3(
      positionLocal.x.mul(tread).add(mix(gapA, gapB, stepT)),
      positionLocal.y.add(held).add(WAVE_Y),
      positionLocal.z.sub(0.05)
    )
  );
  stairMat.emissiveNode = sapphire
    .mul(float(0.42).add(U.hit.mul(0.4)))
    .add(accent.mul(printIn(stairMat, solid)));
  const stairs = new THREE.InstancedMesh(
    new THREE.BoxGeometry(1, 0.014, 0.03),
    stairMat,
    STAIR_STEPS
  );

  // Their shaders move them, so their bounds would lie.
  for (const mesh of [body, bodyWire, ticks, loop, stairs]) {
    mesh.frustumCulled = false;
  }
  group.add(body, bodyWire, ticks, stairs, loop);
  group.rotation.set(0.18, -0.3, 0);

  // A caliper is flat, and the stage's camera orbits without end: seen edge-on it would vanish to
  // a line. So the caliper turns after the camera, lagging it, and is always seen face-on or at
  // three-quarters; the lag and a slow sway keep it turning.
  let cameraAz = 0;
  body.onBeforeRender = (_renderer, _scene, camera) => {
    cameraAz = Math.atan2(camera.position.x, camera.position.z);
  };
  let facing = Number.NaN;
  let sway = 0;
  return (dt, moving) => {
    if (Number.isNaN(facing) || !moving) {
      facing = cameraAz;
    }
    if (moving) {
      sway += dt;
      const lag = cameraAz - facing;
      const turn = lag - Math.round(lag / TWO_PI_RAD) * TWO_PI_RAD;
      facing += turn * (1 - Math.exp(-dt / FOLLOW_SECONDS));
    }
    group.rotation.y = facing - 0.3 + Math.sin(sway * 0.35) * 0.3;
  };
};

export default caliper;
