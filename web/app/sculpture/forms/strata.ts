// Subprint: stacked obsidian slabs, one per printed generation, shearing against each other on the
// bar with resonance veins rippling across them. A hand detunes the stack as the plug-in spreads a
// Reese: dragging across shears the layers, the top one way and the bottom the other; let go and
// each sways back at its own slightly different rate, so they drift in and out of line and beat
// against each other until they settle, glowing as they swing. A tap knocks them into beating.

import type { Node } from "three/webgpu";

import { followHand } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const LAYERS = 7;
// How far a drag across shears the outer layers (stack units a sculpture radius), and the most.
const SHEAR_GAIN = 0.55;
const MAX_SHEAR = 0.5;
const HOLD_FOLLOW = 20;
// Each layer's sway: the lowest's rate and each next one's step up (Hz), and how long a sway
// takes to settle.
const SWAY_HZ = 1.1;
const SWAY_HZ_STEP = 0.22;
const SETTLE_TAU = 3;
// A tap's and the dock's Hit's knock (stack units a second, outer layers).
const TAP_KICK = 1.6;
const HIT_KICK = 2.6;
const GLOW = 1.4;
const STEP = 1 / 120;
const REST = 1e-3;

const strata: FormBuilder = ({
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
    smoothstep,
    sin,
    cos,
    abs,
    uniform,
    uniformArray,
    instanceIndex,
    positionGeometry,
    TWO_PI,
  } = TSL;
  const { displace, printIn, filmThickness, glassMaterial, wireMaterial } =
    helpers;
  const emerald = vec3(0.08, 0.92, 0.68);
  const amber = vec3(0.98, 0.68, 0.22);
  const layers = LAYERS;
  // Each layer's sway along the way the player sees as across.
  const sway: number[] = Array.from({ length: LAYERS }, () => 0);
  const swayNode = uniformArray<"float">(sway, "float");
  const across = uniform(new THREE.Vector3(1, 0, 0));
  const swayOf = swayNode.element(instanceIndex.toUint());
  const idx = instanceIndex.toFloat();
  const normIdx = idx.div(float(layers - 1)).sub(0.5);
  // g is a point in its slab's own coordinates.
  const waveAt = Fn(([g]: [Node<"vec3">]) => {
    const k = mix(float(2.4), float(7), U.formant);
    const ridge = sin(g.x.mul(k).add(U.time.mul(1.1)).add(idx.mul(0.85)))
      .mul(cos(g.z.mul(k.mul(0.75)).sub(U.time.mul(0.65))))
      .mul(mix(float(0.03), float(0.13), U.open));
    const shear = sin(U.bars.mul(TWO_PI.div(4)).add(idx.mul(0.9)))
      .mul(normIdx)
      .mul(mix(float(0.08), float(0.42), U.slice));
    const pulse = U.hit.mul(0.22).mul(normIdx);
    return vec3(
      shear,
      ridge.add(pulse),
      cos(U.time.mul(0.7).add(idx)).mul(U.chaos).mul(0.18)
    ).add(across.mul(swayOf));
  });
  // The inverse of each slab's matrix (set below): a point of the stack in its slab's coordinates.
  const slabScale = float(1).sub(abs(normIdx).mul(0.34));
  const slabTurn = normIdx.mul(0.36);
  const toSlab = (p: Node<"vec3">): Node<"vec3"> => {
    const y = p.y.sub(normIdx.mul(1.5));
    const c = cos(slabTurn);
    const sn = sin(slabTurn);
    return vec3(
      c.mul(p.x).sub(sn.mul(p.z)).div(slabScale),
      y,
      sn.mul(p.x).add(c.mul(p.z)).div(slabScale)
    );
  };
  const wave = waveAt(positionGeometry);
  const { position, shaded } = displace((p) => waveAt(toSlab(p)));
  const mat = glassMaterial({
    color: 0xd6_e8_e2,
    roughness: 0.15,
  });
  mat.positionNode = shaded;
  mat.iridescenceThicknessNode = filmThickness(240, 880);
  const seam = printIn(mat, solid);
  const veinMix = smoothstep(float(-0.4), float(0.4), normIdx);
  mat.emissiveNode = mix(emerald, amber, veinMix)
    .mul(abs(wave.y).mul(2.6).add(0.05))
    .add(accent.mul(seam.mul(1.6)))
    .add(emerald.mul(U.hit.mul(0.5)))
    .add(amber.mul(abs(swayOf).mul(GLOW)));
  const slabs = new THREE.InstancedMesh(
    new THREE.BoxGeometry(1.95, 0.11, 1.4, 64, 1, 46),
    mat,
    layers
  );
  const wire = new THREE.InstancedMesh(
    new THREE.BoxGeometry(1.95, 0.11, 1.4, 16, 1, 10),
    wireMaterial(emerald, wireOpacity),
    layers
  );
  wire.material.positionNode = position;
  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const s = new THREE.Vector3();
  const v = new THREE.Vector3();
  const axisY = new THREE.Vector3(0, 1, 0);
  for (let j = 0; j < layers; j += 1) {
    const t = j / (layers - 1) - 0.5;
    const scale = 1 - Math.abs(t) * 0.34;
    v.set(0, t * 1.5, 0);
    q.setFromAxisAngle(axisY, t * 0.36);
    s.set(scale, 1, scale);
    m.compose(v, q, s);
    slabs.setMatrixAt(j, m);
  }
  wire.instanceMatrix = slabs.instanceMatrix;

  const spineMat = new THREE.MeshStandardNodeMaterial({
    color: 0x09_13_16,
    metalness: 0.4,
    roughness: 0.25,
  });
  spineMat.emissiveNode = emerald
    .mul(float(0.8).add(U.hit.mul(0.8)))
    .add(accent.mul(printIn(spineMat, solid)));
  const spine = new THREE.Mesh(
    new THREE.CylinderGeometry(0.035, 0.035, 2.1, 24, 1),
    spineMat
  );
  // Their shader moves them across, so their bounds would lie.
  slabs.frustumCulled = false;
  wire.frustumCulled = false;
  group.add(slabs, wire, spine);
  group.rotation.x = 0.34;

  const follower = followHand(hand, stage, id);
  const up = new THREE.Vector3(0, 1, 0);
  const right = new THREE.Vector3();
  const toGroup = new THREE.Quaternion();
  // Each layer's place in the stack (−0.5 bottom to 0.5 top), sway speed and rate.
  const place = Array.from(
    { length: LAYERS },
    (_, i) => i / (LAYERS - 1) - 0.5
  );
  const speed = Array.from({ length: LAYERS }, () => 0);
  const omega = Array.from(
    { length: LAYERS },
    (_, i) => 2 * Math.PI * (SWAY_HZ + SWAY_HZ_STEP * i)
  );

  // The way the player sees as across, in the stack's own frame and level with its layers.
  const aimAcross = (): void => {
    right.crossVectors(up, hand.eye).normalize();
    toGroup.copy(group.quaternion).invert();
    right.applyQuaternion(toGroup);
    right.y = 0;
    if (right.lengthSq() > 1e-6) {
      across.value.copy(right.normalize());
    }
  };

  const knock = (power: number): void => {
    for (let i = 0; i < LAYERS; i += 1) {
      speed[i] += place[i] * 2 * power;
    }
  };

  const play = (dt: number): void => {
    const now = follower.step();
    if (now.held) {
      const shear = Math.max(
        -MAX_SHEAR,
        Math.min(MAX_SHEAR, hand.dragX * SHEAR_GAIN)
      );
      const follow = 1 - Math.exp(-HOLD_FOLLOW * dt);
      for (let i = 0; i < LAYERS; i += 1) {
        const goal = shear * place[i] * 2;
        const next = sway[i] + (goal - sway[i]) * follow;
        speed[i] = (next - sway[i]) / Math.max(dt, 1e-4);
        sway[i] = next;
      }
    } else {
      if (now.tapped) {
        knock(TAP_KICK);
      }
      if (now.hit) {
        knock(HIT_KICK);
      }
      const damping = 2 / SETTLE_TAU;
      for (let left = dt; left > 0; left -= STEP) {
        const h = Math.min(STEP, left);
        for (let i = 0; i < LAYERS; i += 1) {
          speed[i] -= (omega[i] * omega[i] * sway[i] + damping * speed[i]) * h;
          sway[i] += speed[i] * h;
        }
      }
      if (
        sway.every((x, i) => Math.abs(x) < REST && Math.abs(speed[i]) < REST)
      ) {
        sway.fill(0);
        speed.fill(0);
      }
    }
  };

  return {
    busy: () =>
      follower.holding() || sway.some((x, i) => x !== 0 || speed[i] !== 0),
    update: (dt, moving) => {
      if (moving) {
        group.rotation.y += dt * 0.11;
      }
      aimAcross();
      play(dt);
    },
  };
};

export default strata;
