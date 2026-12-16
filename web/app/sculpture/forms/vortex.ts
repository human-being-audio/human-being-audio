// Orbit Tension: four orbital glass node rings linked by opposing counter-rotating spiral filaments
// around a glowing central morph core that warps and accelerates with Swirl and Chaos. A hand
// pulls the core: a press grabs it off centre, the filaments stretch after it, their inner shards
// most, and the node rings turn to it, all glowing with the tension. Let go and it returns on a
// spring, the plug-in's Spring return: it springs back through the centre, and a flick on release
// slings it into an orbit that decays to rest.

import type { Vector3 } from "three/webgpu";

import { followHand } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const RIBBON_SEGMENTS = 18;
// How far the core can be pulled, and how hard the hand holds it.
const PULL_MAX = 0.75;
const HOLD_FOLLOW = 18;
// The return spring: its stiffness (1/s², a 1.2 s swing) and damping (1/s, a swing's height halves
// in about a second).
const SPRING = 26;
const DAMPING = 1.3;
// A release keeps the hand's flick, up to this speed.
const MAX_FLING = 4;
// How much of the pull each filament shard and node ring follows: inner shards most.
const SHARD_FOLLOW = 0.9;
const SHARD_FOLLOW_OUTER = 0.2;
const RING_FOLLOW = 0.3;
const HIT_FLING = 2.4;
const STEP = 1 / 120;
const REST = 2e-3;

const vortex: FormBuilder = ({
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
    uniform,
    instanceIndex,
    positionLocal,
    TWO_PI,
  } = TSL;
  const { deform, printIn, filmThickness, glassMaterial, wireMaterial } =
    helpers;

  const violet = vec3(0.68, 0.36, 0.96);
  const cyan = vec3(0.26, 0.84, 0.94);
  const idx = instanceIndex.toFloat();
  const norm = idx.div(RIBBON_SEGMENTS - 1);

  // Where the core is pulled to, in the vortex's own frame, and how hard (0 → 1).
  const pull = uniform(new THREE.Vector3());
  const tension = uniform(0);

  const displace = Fn(() => {
    const angle = norm.mul(TWO_PI.mul(2)).add(U.bars.mul(TWO_PI.div(4)));
    const swirlAmp = mix(float(0.05), float(0.18), U.slice).add(
      U.hit.mul(0.14)
    );
    const orbit = vec3(
      cos(angle).mul(swirlAmp),
      sin(angle.mul(1.5).add(U.formant.mul(TWO_PI))).mul(
        mix(float(0.04), float(0.16), U.open)
      ),
      sin(angle).mul(swirlAmp)
    );
    const flutter = sin(
      positionLocal.x.mul(7).add(U.time.mul(1.8)).add(norm.mul(TWO_PI))
    )
      .mul(U.chaos)
      .mul(0.035);
    const stretch = pull.mul(
      mix(float(SHARD_FOLLOW), float(SHARD_FOLLOW_OUTER), norm)
    );
    return orbit.add(vec3(0, flutter, 0)).add(stretch);
  })();

  const pos = deform(positionLocal.add(displace));
  const mat = glassMaterial({
    color: 0xe8_dc_f8,
    flatShading: true,
    roughness: 0.14,
  });
  mat.positionNode = pos;
  mat.iridescenceThicknessNode = filmThickness(280, 820);
  const seam = printIn(mat, solid);
  const tint = mix(violet, cyan, norm);
  mat.emissiveNode = tint
    .mul(abs(displace.y).mul(2.1).add(0.08).add(tension.mul(1.6)))
    .add(accent.mul(seam.mul(1.6)))
    .add(cyan.mul(U.hit.mul(0.45)));

  const shardGeo = new THREE.BoxGeometry(0.18, 0.055, 0.12, 2, 2, 2);
  const shards = new THREE.InstancedMesh(shardGeo, mat, RIBBON_SEGMENTS);
  const wire = new THREE.InstancedMesh(
    new THREE.BoxGeometry(0.18, 0.055, 0.12, 1, 1, 1),
    wireMaterial(violet, wireOpacity),
    RIBBON_SEGMENTS
  );
  wire.material.positionNode = pos;
  // Their shader moves them after the core, so their bounds would lie.
  shards.frustumCulled = false;
  wire.frustumCulled = false;

  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const e = new THREE.Euler();
  const s = new THREE.Vector3();
  const v = new THREE.Vector3();
  for (let i = 0; i < RIBBON_SEGMENTS; i += 1) {
    const t = i / (RIBBON_SEGMENTS - 1);
    const arm = i % 2 === 0 ? 0 : Math.PI;
    const theta = arm + t * Math.PI * 2.4;
    const radius = 0.26 + 0.72 * t;
    const y = (t - 0.5) * 0.76 * (i % 2 === 0 ? 1 : -1);
    v.set(Math.cos(theta) * radius, y, Math.sin(theta) * radius);
    e.set(0.32 * Math.sin(theta), -theta, 0.45 * t);
    q.setFromEuler(e);
    const scale = 0.65 + 0.65 * Math.sin(t * Math.PI);
    s.set(scale, 1, scale);
    m.compose(v, q, s);
    shards.setMatrixAt(i, m);
  }
  wire.instanceMatrix = shards.instanceMatrix;

  const ringMat = glassMaterial({
    color: 0xd8_e8_f8,
    opacity: 0.72,
    roughness: 0.1,
    transparent: true,
  });
  ringMat.emissiveNode = mix(cyan, violet, float(0.5)).mul(
    float(0.24).add(U.hit.mul(0.5)).add(tension.mul(1.4))
  );
  const ringGeo = new THREE.TorusGeometry(0.22, 0.026, 10, 64);
  const nodeOffsets: readonly (readonly [number, number, number])[] = [
    [-0.68, 0.34, 0.24],
    [0.68, -0.34, 0.24],
    [-0.68, -0.34, -0.24],
    [0.68, 0.34, -0.24],
  ];
  const rings = nodeOffsets.map(([nx, ny, nz]) => {
    const ring = new THREE.Mesh(ringGeo, ringMat);
    ring.position.set(nx, ny, nz);
    ring.lookAt(0, 0, 0);
    group.add(ring);
    return { home: new THREE.Vector3(nx, ny, nz), ring };
  });

  const coreMat = new THREE.MeshStandardNodeMaterial({
    color: 0x16_12_22,
    metalness: 0.6,
    roughness: 0.15,
  });
  coreMat.emissiveNode = accent.mul(
    float(0.85)
      .add(U.hit.mul(0.95))
      .add(tension.mul(1.6))
      .add(printIn(coreMat, solid))
  );
  const core = new THREE.Mesh(new THREE.OctahedronGeometry(0.2, 2), coreMat);

  group.add(shards, wire, core);
  group.rotation.x = 0.24;

  const follower = followHand(hand, stage, id);
  // The core's place and speed in the stage's frame round the vortex's centre, so the vortex's own
  // turn does not carry it round.
  const at = new THREE.Vector3();
  const speed = new THREE.Vector3();
  const goal = new THREE.Vector3();
  const toGroup = new THREE.Quaternion();
  const lookAt = new THREE.Vector3();
  let spin = 0;

  const reach = (out: Vector3): Vector3 => {
    out
      .copy(hand.point)
      .sub(group.position)
      .divideScalar(group.scale.x || 1);
    return out.length() > PULL_MAX ? out.setLength(PULL_MAX) : out;
  };

  const stepCore = (dt: number): void => {
    const now = follower.step();
    if (now.held) {
      reach(goal);
      const follow = 1 - Math.exp(-HOLD_FOLLOW * dt);
      speed
        .copy(goal)
        .sub(at)
        .multiplyScalar(follow / Math.max(dt, 1e-4));
      at.lerp(goal, follow);
    } else {
      if (now.released) {
        speed.copy(hand.velocity).divideScalar(group.scale.x || 1);
        if (speed.length() > MAX_FLING) {
          speed.setLength(MAX_FLING);
        }
      }
      if (now.hit) {
        speed.set(HIT_FLING, 0, HIT_FLING * 0.4);
        follower.flash(0.3);
      }
      for (let left = dt; left > 0; left -= STEP) {
        const h = Math.min(STEP, left);
        speed.addScaledVector(at, -SPRING * h);
        speed.multiplyScalar(Math.exp(-DAMPING * h));
        at.addScaledVector(speed, h);
      }
      if (at.lengthSq() < REST * REST && speed.lengthSq() < REST * REST) {
        at.set(0, 0, 0);
        speed.set(0, 0, 0);
      }
    }
    toGroup.copy(group.quaternion).invert();
    pull.value.copy(at).applyQuaternion(toGroup);
    tension.value = Math.min(1, at.length() / PULL_MAX);
    core.position.copy(pull.value);
    for (const { home, ring } of rings) {
      ring.position.copy(home).addScaledVector(pull.value, RING_FOLLOW);
      ring.lookAt(core.getWorldPosition(lookAt));
    }
  };

  return {
    busy: () => follower.holding() || at.lengthSq() > 0 || speed.lengthSq() > 0,
    update: (dt, moving) => {
      if (moving) {
        group.rotation.y += dt * 0.22;
        spin += dt;
      }
      // The core turns faster as it flies.
      spin += dt * speed.length() * 0.8;
      core.rotation.set(0, -spin * 0.48, spin * 0.24);
      stepCore(dt);
    },
  };
};

export default vortex;
