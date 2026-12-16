// Nitride: a luminous faceted octahedral crystal prism suspended inside dual counter-rotating
// refractive filter rings, splitting electric amethyst, glacial cyan, and opal gold light. A hand
// plays its FM: held, the modulation index rises; the stacked plates become the spectrum, the
// lowest the carrier and each one up the next sideband, lit by its Bessel amplitude, so the energy
// climbs the stack as the index grows; the crystal's facets band with the modulated wave and the
// rings spin up, the second turning at the ratio times the first. Dragging across sets the ratio.
// Let go and the index falls back.

import { followHand } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const FACET_SLICES = 10;
// The index: its height, how fast a hold raises it and how fast it falls once let go.
const MAX_INDEX = 5;
const RISE_TAU = 0.7;
const FALL_TAU = 0.5;
// The index at which the carrier shows whole: below it the stack fades in.
const FULL_AT = 0.4;
// The ratio of modulator to carrier: where it starts, how far a drag across moves it (a sculpture
// radius), and its range.
const START_RATIO = 1;
const RATIO_GAIN = 1.5;
const MIN_RATIO = 0.5;
const MAX_RATIO = 4;
// The rings' spin a unit of index (radians a second), and a lit plate's swell.
const RING_SPIN = 0.5;
const PLATE_SWELL = 0.35;
const HIT_INDEX = 4;
const REST = 1e-3;

// The Bessel function of the first kind: a sideband's amplitude at an index.
const bessel = (n: number, x: number): number => {
  const half = x / 2;
  let term = half ** n;
  for (let k = 2; k <= n; k += 1) {
    term /= k;
  }
  let sum = term;
  for (let m = 1; m < 24; m += 1) {
    term *= (-half * half) / (m * (m + n));
    sum += term;
  }
  return sum;
};

const octahedron: FormBuilder = ({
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
    sin,
    cos,
    abs,
    smoothstep,
    uniform,
    instanceIndex,
    instancedDynamicBufferAttribute,
    positionLocal,
    TWO_PI,
  } = TSL;
  const { deform, printIn, filmThickness, glassMaterial, wireMaterial } =
    helpers;

  const amethyst = vec3(0.68, 0.42, 0.98);
  const cyan = vec3(0.32, 0.84, 0.96);
  const gold = vec3(0.96, 0.72, 0.34);
  // The FM as the hand plays it: the index, the ratio, and how much of it shows (0 at rest).
  const fmIndex = uniform(0);
  const fmRatio = uniform(START_RATIO);
  const fmShown = uniform(0);

  // Central octahedral prism whose facets breathe with Wavetable Pos, Warp, and Thru-Zero FM
  const crystalDisplace = Fn(() => {
    const wave = sin(
      positionLocal.y.mul(5.5).add(U.time.mul(1.8)).add(U.formant.mul(TWO_PI))
    ).mul(mix(float(0.03), float(0.14), U.open));
    const fmRipple = cos(
      positionLocal.x
        .mul(7)
        .sub(positionLocal.z.mul(6))
        .add(U.bars.mul(TWO_PI.div(2)))
    )
      .mul(U.chaos)
      .mul(0.06);
    const pulse = U.hit.mul(0.08);
    return vec3(
      wave.add(fmRipple),
      wave.mul(0.6).add(pulse),
      fmRipple.mul(-0.8)
    );
  })();

  const crystalPos = deform(positionLocal.add(crystalDisplace));
  const crystalMat = glassMaterial({
    color: 0xe6_dc_ff,
    flatShading: true,
    roughness: 0.08,
  });
  crystalMat.positionNode = crystalPos;
  crystalMat.iridescenceThicknessNode = filmThickness(240, 820);
  const seam = printIn(crystalMat, solid);
  // The modulated wave up the crystal: bands that crowd and spread as the index and ratio move.
  const carrier = positionLocal.y.mul(9).sub(U.time.mul(2.4));
  const fmWave = sin(carrier.add(fmIndex.mul(sin(carrier.mul(fmRatio)))));
  crystalMat.emissiveNode = mix(amethyst, cyan, U.slice)
    .mul(abs(crystalDisplace.x).mul(2.2).add(0.12))
    .add(accent.mul(seam.mul(1.7)))
    .add(gold.mul(U.hit.mul(0.45)))
    .add(
      mix(cyan, gold, fmWave.mul(0.5).add(0.5)).mul(
        smoothstep(0.35, 0.95, fmWave).mul(fmShown).mul(1.6)
      )
    );

  const coreGeo = new THREE.OctahedronGeometry(0.76, 0);
  coreGeo.scale(0.86, 1.24, 0.86);
  const core = new THREE.Mesh(coreGeo, crystalMat);

  const coreWireGeo = new THREE.OctahedronGeometry(0.77, 0);
  coreWireGeo.scale(0.86, 1.24, 0.86);
  const coreWire = new THREE.Mesh(
    coreWireGeo,
    wireMaterial(amethyst, wireOpacity)
  );
  coreWire.material.positionNode = crystalPos;

  // Stacked wavetable crystal refraction plates orbiting the equatorial plane
  const idx = instanceIndex.toFloat();
  const norm = idx.div(FACET_SLICES - 1);
  const sliceDisplace = Fn(() => {
    const scan = sin(norm.mul(TWO_PI).add(U.bars.mul(TWO_PI.div(4)))).mul(
      mix(float(0.04), float(0.16), U.slice)
    );
    const lift = cos(norm.mul(TWO_PI.mul(2)).sub(U.time.mul(1.4)))
      .mul(mix(float(0.02), float(0.09), U.open))
      .add(U.hit.mul(0.09));
    return vec3(scan.mul(0.35), lift, scan.mul(-0.35));
  })();

  const slicePos = deform(positionLocal.add(sliceDisplace));
  // Per plate, its sideband's amplitude as it shows.
  const bandData = new Float32Array(FACET_SLICES);
  const bandAttribute = new THREE.InstancedBufferAttribute(bandData, 1);
  const band = instancedDynamicBufferAttribute<"float">(bandAttribute, "float");
  const sliceMat = glassMaterial({
    color: 0xd8_f0_ff,
    flatShading: true,
    roughness: 0.14,
  });
  sliceMat.positionNode = slicePos;
  sliceMat.iridescenceThicknessNode = filmThickness(300, 700);
  const sliceSeam = printIn(sliceMat, solid);
  sliceMat.emissiveNode = mix(amethyst, cyan, norm)
    .mul(float(0.16).add(abs(sliceDisplace.y).mul(1.8)))
    .add(accent.mul(sliceSeam.mul(1.2)))
    .add(gold.mul(band.mul(2.8)));

  const sliceGeo = new THREE.CylinderGeometry(0.96, 0.96, 0.018, 4, 1);
  const slices = new THREE.InstancedMesh(sliceGeo, sliceMat, FACET_SLICES);
  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const euler = new THREE.Euler();
  const sc = new THREE.Vector3();
  const tr = new THREE.Vector3();
  // The lowest plate is the carrier; each one up is the next sideband.
  const placePlates = (): void => {
    for (let i = 0; i < FACET_SLICES; i += 1) {
      const t = i / (FACET_SLICES - 1) - 0.5;
      const rad = (1 - Math.abs(t) * 0.74) * (1 + bandData[i] * PLATE_SWELL);
      tr.set(0, t * 1.18, 0);
      euler.set(0, Math.PI * 0.25 + t * 0.35, 0);
      q.setFromEuler(euler);
      sc.set(rad, 1, rad);
      m.compose(tr, q, sc);
      slices.setMatrixAt(i, m);
    }
    slices.instanceMatrix.needsUpdate = true;
  };
  placePlates();

  // Dual refractive filter orbit rings (Filter 1 Amethyst + Filter 2 Cyan)
  const ring1Mat = new THREE.MeshStandardNodeMaterial({
    color: 0x12_10_1a,
    metalness: 0.65,
    roughness: 0.14,
  });
  ring1Mat.emissiveNode = amethyst.mul(
    float(0.65)
      .add(U.hit.mul(0.75))
      .add(fmShown.mul(0.9))
      .add(printIn(ring1Mat, solid))
  );
  const ring1 = new THREE.Mesh(
    new THREE.TorusGeometry(1.12, 0.016, 10, 192),
    ring1Mat
  );
  ring1.rotation.set(Math.PI * 0.42, 0.22, 0);

  const ring2Mat = new THREE.MeshStandardNodeMaterial({
    color: 0x10_16_1a,
    metalness: 0.65,
    roughness: 0.14,
  });
  ring2Mat.emissiveNode = cyan.mul(
    float(0.6)
      .add(U.open.mul(0.55))
      .add(fmShown.mul(0.9))
      .add(printIn(ring2Mat, solid))
  );
  const ring2 = new THREE.Mesh(
    new THREE.TorusGeometry(1.04, 0.014, 10, 192),
    ring2Mat
  );
  ring2.rotation.set(Math.PI * 0.58, -0.26, 0.18);

  group.add(core, coreWire, slices, ring1, ring2);

  const follower = followHand(hand, stage, id);
  let ratioAtPress = START_RATIO;

  const play = (dt: number): void => {
    const now = follower.step();
    if (now.pressed) {
      ratioAtPress = fmRatio.value;
    }
    if (now.held) {
      fmIndex.value +=
        (MAX_INDEX - fmIndex.value) * (1 - Math.exp(-dt / RISE_TAU));
      fmRatio.value = Math.max(
        MIN_RATIO,
        Math.min(MAX_RATIO, ratioAtPress + hand.dragX * RATIO_GAIN)
      );
    } else {
      fmIndex.value *= Math.exp(-dt / FALL_TAU);
      if (fmIndex.value < REST) {
        fmIndex.value = 0;
      }
    }
    if (now.hit) {
      fmIndex.value = Math.max(fmIndex.value, HIT_INDEX);
      follower.flash(0.2);
    }
    fmShown.value = Math.min(1, fmIndex.value / FULL_AT);
    for (let i = 0; i < FACET_SLICES; i += 1) {
      bandData[i] = Math.abs(bessel(i, fmIndex.value)) * fmShown.value;
    }
    bandAttribute.needsUpdate = true;
    placePlates();
  };

  return {
    busy: () => follower.holding() || fmIndex.value > 0,
    update: (dt, moving) => {
      play(dt);
      const spin = (moving ? 0.48 : 0) + fmIndex.value * RING_SPIN;
      ring1.rotation.z += dt * spin;
      ring2.rotation.z -=
        dt * spin * (fmIndex.value > 0 ? fmRatio.value : 0.78);
    },
  };
};

export default octahedron;
