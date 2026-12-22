// Varactor: a sine pushed through a wavefolder. The nearest strand is the bare tone and each one
// behind it is driven harder, so its peaks turn back on themselves and light where they fold;
// Formant drives them all. Every beat strikes the low-pass gate, whose light runs down the wave
// and dies slowly, as the plug-in's photoresistor does. A hand drives the folder (up) and shifts
// its symmetry (across); a tap strikes the gate.

import { followHand } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const STRANDS = 17;
const X = 1.4;
const DEPTH = 1.5;
const DRIVE = 2.2;
const SKEW = 0.55;
const FOLLOW = 8;
const HOME = 2.6;
// The gate's strike and its slow close (1/s).
const CLOSE = 2.1;
const REST = 1e-3;

const fold: FormBuilder = ({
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
  const { exp, float, instanceIndex, mix, sin, smoothstep, uniform, vec3 } =
    TSL;
  const { glassMaterial, strand, strandAt } = helpers;
  // 0 at the front strand, 1 at the back.
  const back = instanceIndex.toFloat().div(STRANDS - 1);
  const drive = uniform(0);
  const skew = uniform(0);
  const gate = uniform(0);

  // What the folder is fed, and how far past its first fold that is.
  const fed = (t: typeof strandAt) =>
    sin(
      t
        .mul(Math.PI * 4)
        .sub(U.bars.mul(Math.PI))
        .add(back.mul(0.5))
    )
      .add(skew)
      .mul(
        mix(float(1.2), mix(float(2.6), float(4.6), U.formant), back).add(
          drive.mul(back.mul(0.7).add(0.3))
        )
      );
  const material = glassMaterial({
    film: [260, 800],
    iridescence: 0.7,
    metalness: 1,
    roughness: 0.16,
  });
  material.positionNode = strand(
    (t) =>
      vec3(
        mix(float(-X), float(X), t),
        sin(fed(t)).mul(mix(float(0.66), float(0.8), U.open)),
        mix(float(DEPTH / 2), float(-DEPTH / 2), back)
      ),
    (t) =>
      sin(t.mul(Math.PI))
        .max(0)
        .pow(0.3)
        .mul(mix(float(0.034), float(0.024), back))
        .mul(U.hit.mul(0.5).add(1)),
    [0, 0, 1]
  );
  const amber = vec3(1, 0.7, 0.22);
  const folded = smoothstep(1.5, 2.6, fed(strandAt).abs());
  material.colorNode = mix(vec3(0.94), mix(accent, amber, back), 0.5);
  material.emissiveNode = mix(accent, amber, back).mul(
    folded
      .mul(0.32)
      .add(exp(strandAt.mul(-3.4)).mul(gate).mul(1.5))
      .add(U.hit.mul(0.35))
      .add(0.02)
  );
  group.add(
    new THREE.InstancedMesh(
      solids.strand({ reach: 1.62, segments: 224, sides: 10 }),
      material,
      STRANDS
    )
  );
  group.rotation.set(0.42, -0.5, 0);

  const follower = followHand(hand, stage, id);
  let beat = -1;
  return {
    busy: () =>
      follower.holding() ||
      gate.value > REST ||
      Math.abs(drive.value) > REST ||
      Math.abs(skew.value) > REST,
    update: (dt, moving) => {
      const now = follower.step();
      const k = 1 - Math.exp(-(now.held ? FOLLOW : HOME) * dt);
      const up = now.held ? Math.max(-0.4, Math.min(1, hand.dragY)) : 0;
      const across = now.held ? Math.max(-1, Math.min(1, hand.dragX)) : 0;
      drive.value += (up * DRIVE - drive.value) * k;
      skew.value += (across * SKEW - skew.value) * k;
      const step = Math.floor(U.bars.value * 4);
      const struck = now.tapped || now.hit;
      if (struck || (moving && step !== beat)) {
        gate.value = struck ? 1.4 : Math.max(gate.value, 0.7);
      } else {
        gate.value *= Math.exp(-CLOSE * dt);
      }
      beat = step;
    },
  };
};

export default fold;
