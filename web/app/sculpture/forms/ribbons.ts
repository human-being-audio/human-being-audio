// HBA-3X12: twelve voices in three bands of harmonics, each band swaying to its own clock. The low
// band winds slowly, the middle one faster and the top one flutters; a light runs each band once a
// turn of its clock, and the three meet at the bar line. A hand shears them out of step (across)
// and pulls the bands apart (up); let go and they fall back into time.

import { followHand } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const BANDS = 3;
const VOICES = 4;
const X = 1.45;
// How far a drag shears the outer bands (turns), how far it parts them, and how they follow it.
const SHEAR = 0.6;
const PART = 0.42;
const FOLLOW = 9;
const HOME = 3.2;
const REST = 1e-3;

const ribbons: FormBuilder = ({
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
  const { cos, exp, float, instanceIndex, mix, sin, uniform, vec3, TWO_PI } =
    TSL;
  const { glassMaterial, strand, strandAt } = helpers;
  const index = instanceIndex.toFloat();
  // −1, 0, 1 from the low band to the high, and −1.5 to 1.5 across the band's four voices.
  const band = index.div(VOICES).floor().sub(1);
  const voice = index.mod(VOICES).sub((VOICES - 1) / 2);
  const cycles = band.add(2);
  const shear = uniform(0);
  const part = uniform(0);
  // The bands gather as the bar turns over, then spread again.
  const gather = exp(U.bars.fract().mul(-5));
  const clock = U.bars.mul(cycles).mul(0.5);

  const material = glassMaterial({
    film: [260, 700],
    iridescence: 0.5,
    metalness: 1,
    roughness: 0.2,
  });
  material.positionNode = strand(
    (t) => {
      const turn = t
        .mul(cycles)
        .sub(clock)
        .add(shear.mul(band))
        .add(voice.mul(U.chaos).mul(0.05))
        .mul(TWO_PI);
      const swing = float(0.36).sub(band.mul(0.07));
      return vec3(
        mix(float(-X), float(X), t).add(voice.mul(0.105)),
        band
          .mul(mix(float(0.5), float(0.76), U.open).add(part))
          .mul(float(1).sub(gather.mul(0.16)))
          .add(sin(turn).mul(swing)),
        cos(turn).mul(swing)
      );
    },
    // A band's rods taper to points, thinner the higher it runs.
    (t) =>
      float(0.05)
        .sub(band.mul(0.013))
        .mul(sin(t.mul(Math.PI)).max(0).pow(0.35))
        .mul(U.hit.mul(0.5).add(1)),
    [1, 0, 0]
  );
  const low = vec3(1, 0.42, 0.12);
  const high = vec3(0.16, 0.84, 0.86);
  const tint = mix(mix(accent, low, band.negate().max(0)), high, band.max(0));
  material.colorNode = mix(vec3(0.92), tint, 0.62);
  const light = strandAt.sub(clock.fract().mul(1.3).sub(0.15)).div(0.07);
  material.emissiveNode = tint.mul(
    exp(light.mul(light).negate())
      .mul(1.5)
      .add(gather.mul(0.1))
      .add(U.hit.mul(0.45))
      .add(0.03)
  );
  group.add(
    new THREE.InstancedMesh(
      solids.strand({ reach: 1.55, segments: 160 }),
      material,
      BANDS * VOICES
    )
  );
  group.rotation.set(0.2, -0.32, -0.1);

  const follower = followHand(hand, stage, id);
  return {
    busy: () =>
      follower.holding() ||
      Math.abs(shear.value) > REST ||
      Math.abs(part.value) > REST,
    update: (dt) => {
      const now = follower.step();
      const k = 1 - Math.exp(-(now.held ? FOLLOW : HOME) * dt);
      const across = now.held ? Math.max(-1, Math.min(1, hand.dragX)) : 0;
      const up = now.held ? Math.max(-0.6, Math.min(1, hand.dragY)) : 0;
      shear.value += (across * SHEAR - shear.value) * k;
      part.value += (up * PART - part.value) * k;
      if (now.tapped) {
        follower.flash(1);
      }
    },
  };
};

export default ribbons;
