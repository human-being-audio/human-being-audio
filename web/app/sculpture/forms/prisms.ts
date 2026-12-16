// Tract Form: a cluster of cut crystals around a core, each glinting in turn, with a spectral fan
// of light through them. Open spreads the cluster; Slice brightens the fan. A hand sings through
// it: held, the voice rises and three formant peaks light the fan, low to high from its lowest ray
// to its highest, and the crystals at each peak's height glow and swell. Dragging moves the vowel
// as the vowel chart lays it out: across from front vowels (left) to back ones, sliding the second
// formant; down from closed vowels to open ones, raising the first.

import { followHand } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

// The fan spans 200 Hz at its lowest ray to 4 kHz at its highest, on a log scale.
const FAN_LOW_HZ = 200;
const FAN_HIGH_HZ = 4000;
// The vowel's three formants: the first by openness, the second by backness (pulled toward the
// middle as the vowel opens), the third by backness.
const F1_CLOSED = 280;
const F1_OPEN = 820;
const F2_FRONT_CLOSED = 2300;
const F2_FRONT_OPEN = 1700;
const F2_BACK_CLOSED = 750;
const F2_BACK_OPEN = 1100;
const F3_FRONT = 3000;
const F3_BACK = 2500;
const FORMANT_GAIN = [1, 0.8, 0.5] as const;
// How wide a peak lights the fan, and the crystals' wider reach.
const PEAK_WIDTH = 0.075;
const CRYSTAL_WIDTH = 0.1;
// The vowel the cluster sings before a hand moves it: an open "ah".
const REST_BACK = 0.6;
const REST_OPEN = 0.85;
const VOWEL_FOLLOW = 16;
// The voice: how fast it rises while held, how slowly it dies, and its vibrato.
const ATTACK = 12;
const RELEASE_TAU = 0.35;
const VIBRATO_HZ = 5.5;
const VIBRATO_DEPTH = 0.15;
const RAY_WIDTH = 0.012;
const RAY_SWELL = 4;
const CRYSTAL_SWELL = 0.5;
const REST = 1e-3;

const fanAt = (hz: number): number =>
  Math.log(hz / FAN_LOW_HZ) / Math.log(FAN_HIGH_HZ / FAN_LOW_HZ);

const prisms: FormBuilder = ({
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
    float,
    vec3,
    sin,
    pow,
    dot,
    hash,
    instanceIndex,
    instancedDynamicBufferAttribute,
    positionLocal,
    positionGeometry,
    normalView,
    positionViewDirection,
  } = TSL;
  const {
    spectrum,
    fresnel,
    seedInt,
    deform,
    printIn,
    filmThickness,
    wireMaterial,
  } = helpers;
  let seedState = 7;
  const rand = (): number => {
    seedState = (seedState * 16_807) % 2_147_483_647;
    return seedState / 2_147_483_647;
  };
  const base = [
    { p: new THREE.Vector3(0, 0, 0), r: new THREE.Euler(0.2, 0.4, 0), s: 0.62 },
  ];
  for (let i = 0; i < 13; i += 1) {
    const ang = (i / 13) * Math.PI * 2 + rand() * 0.4;
    const y = (rand() - 0.5) * 1.4;
    const R = 0.78 + rand() * 0.34;
    base.push({
      p: new THREE.Vector3(Math.cos(ang) * R, y, Math.sin(ang) * R),
      r: new THREE.Euler(rand() * 3, rand() * 3, rand() * 3),
      s: 0.12 + rand() * 0.2,
    });
  }
  const geo = new THREE.OctahedronGeometry(1, 0);
  const mat = new THREE.MeshPhysicalNodeMaterial({
    clearcoat: 1,
    clearcoatRoughness: 0.02,
    color: 0x1b_1a_26,
    flatShading: true,
    ior: 2.3,
    iridescence: 1,
    iridescenceIOR: 2,
    metalness: 0,
    roughness: 0.03,
    specularIntensity: 1,
  });
  // Per crystal: how much the voice lights it, and where its height sits on the fan.
  const crystalData = new Float32Array(base.length * 2);
  const crystalAttribute = new THREE.InstancedBufferAttribute(crystalData, 2);
  const crystal = instancedDynamicBufferAttribute<"vec2">(
    crystalAttribute,
    "vec2"
  );
  const crystalSing = crystal.x;
  const ii = instanceIndex.toFloat();
  const glint = pow(
    sin(
      U.time
        .mul(float(0.7).add(hash(ii.add(seedInt)).mul(0.35)))
        .add(ii.mul(2.4))
    )
      .mul(0.5)
      .add(0.5),
    6
  );
  mat.positionNode = deform(positionLocal);
  mat.iridescenceThicknessNode = filmThickness(200, 900);
  const seam = printIn(mat, solid);
  mat.emissiveNode = spectrum(
    dot(normalView, positionViewDirection)
      .mul(1.6)
      .add(U.formant)
      .add(U.time.mul(0.03))
  )
    .mul(fresnel().mul(0.45))
    .add(accent.mul(glint.mul(0.55).add(seam.mul(1.6)).add(U.hit.mul(0.5))))
    .add(spectrum(crystal.y.mul(0.85)).mul(crystalSing.mul(3.4)));
  const mesh = new THREE.InstancedMesh(geo, mat, base.length);
  const wire = new THREE.InstancedMesh(
    geo,
    wireMaterial(accent, wireOpacity),
    base.length
  );
  wire.material.positionNode = deform(positionLocal);
  wire.instanceMatrix = mesh.instanceMatrix;

  const RAYS = 13;
  const rayMat = new THREE.MeshStandardNodeMaterial({
    color: 0x00_00_00,
    depthWrite: false,
    transparent: true,
  });
  // Per ray, how much the voice lights it.
  const rayData = new Float32Array(RAYS);
  const rayAttribute = new THREE.InstancedBufferAttribute(rayData, 1);
  const raySing = instancedDynamicBufferAttribute<"float">(
    rayAttribute,
    "float"
  );
  const ri = instanceIndex.toFloat();
  const shimmer = sin(U.time.mul(0.8).add(ri.mul(0.9)))
    .mul(0.2)
    .add(0.8);
  const along = float(1).sub(positionGeometry.z.add(0.5).mul(0.5).add(0.25));
  rayMat.colorNode = vec3(0);
  rayMat.emissiveNode = spectrum(ri.div(RAYS).mul(0.85)).mul(
    shimmer.mul(0.9).add(raySing.mul(5))
  );
  rayMat.opacityNode = solid
    .mul(along)
    .mul(float(0.25).add(U.slice.mul(0.45)).add(raySing.mul(0.6)).min(1));
  rayMat.positionNode = deform(positionLocal);
  const rays = new THREE.InstancedMesh(
    new THREE.CylinderGeometry(0.5, 0.5, 1, 8, 1)
      .rotateX(Math.PI / 2)
      .translate(0, 0, 0.5),
    rayMat,
    RAYS
  );
  // Ray 0 points highest and ray 12 lowest, so the fan reads low to high from the bottom up.
  const rayTurns = Array.from({ length: RAYS }, (_, i) =>
    new THREE.Quaternion().setFromEuler(
      new THREE.Euler(-0.55 + i * 0.092, 1.15, 0)
    )
  );
  const rayFan = Array.from({ length: RAYS }, (_, i) => 1 - i / (RAYS - 1));
  const rayFrom = new THREE.Vector3(0.2, 0, 0);
  const rm = new THREE.Matrix4();
  const rs = new THREE.Vector3();
  const placeRays = (): void => {
    for (let i = 0; i < RAYS; i += 1) {
      const wide = RAY_WIDTH * (1 + rayData[i] * RAY_SWELL);
      rm.compose(rayFrom, rayTurns[i], rs.set(wide, wide, 3));
      rays.setMatrixAt(i, rm);
    }
    rays.instanceMatrix.needsUpdate = true;
  };
  placeRays();
  // Each crystal's height on the fan: the cluster's lowest crystals sit at its low end.
  const crystalFan = base.map((b) =>
    Math.min(1, Math.max(0, (b.p.y + 0.7) / 1.4))
  );
  for (const [i, fan] of crystalFan.entries()) {
    crystalData[i * 2 + 1] = fan;
  }
  group.add(mesh, wire, rays);
  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const sv = new THREE.Vector3();
  const pv = new THREE.Vector3();
  const e = new THREE.Euler();
  let t = 0;

  const follower = followHand(hand, stage, id);
  const up = new THREE.Vector3(0, 1, 0);
  const right = new THREE.Vector3();
  const offset = new THREE.Vector3();
  let voice = 0;
  let vibrato = 0;
  let backness = REST_BACK;
  let openness = REST_OPEN;
  const peaks = [0, 0, 0];

  // Where the hand is across and up the cluster as the player sees it, in cluster radii.
  const readVowel = (): [number, number] => {
    right.crossVectors(up, hand.eye).normalize();
    offset.copy(hand.point).sub(group.position);
    const scale = group.scale.x || 1;
    const across = offset.dot(right) / scale;
    const high = offset.y / scale;
    return [
      Math.min(1, Math.max(0, (across + 1) / 2)),
      Math.min(1, Math.max(0, (1 - high) / 2)),
    ];
  };

  const sing = (dt: number): void => {
    const now = follower.step();
    if (now.held) {
      const [goalBack, goalOpen] = readVowel();
      const follow = 1 - Math.exp(-VOWEL_FOLLOW * dt);
      backness += (goalBack - backness) * follow;
      openness += (goalOpen - openness) * follow;
      voice += (1 - voice) * (1 - Math.exp(-ATTACK * dt));
    } else {
      voice *= Math.exp(-dt / RELEASE_TAU);
      if (voice < REST) {
        voice = 0;
      }
    }
    if (now.hit) {
      voice = 1;
      follower.flash(0.25);
    }
    vibrato = (vibrato + dt * VIBRATO_HZ) % 1;
    const f2Front =
      F2_FRONT_CLOSED + (F2_FRONT_OPEN - F2_FRONT_CLOSED) * openness;
    const f2Back = F2_BACK_CLOSED + (F2_BACK_OPEN - F2_BACK_CLOSED) * openness;
    peaks[0] = fanAt(F1_CLOSED + (F1_OPEN - F1_CLOSED) * openness);
    peaks[1] = fanAt(f2Front + (f2Back - f2Front) * backness);
    peaks[2] = fanAt(F3_FRONT + (F3_BACK - F3_FRONT) * backness);
    const level =
      voice *
      (1 - VIBRATO_DEPTH + VIBRATO_DEPTH * Math.sin(vibrato * Math.PI * 2));
    const lit = (fan: number, width: number): number => {
      let sum = 0;
      for (let k = 0; k < 3; k += 1) {
        const off = (fan - peaks[k]) / width;
        sum += FORMANT_GAIN[k] * Math.exp(-off * off);
      }
      return level * sum;
    };
    for (let i = 0; i < RAYS; i += 1) {
      rayData[i] = lit(rayFan[i], PEAK_WIDTH);
    }
    rayAttribute.needsUpdate = true;
    placeRays();
    // The core is the voice itself; the crystals answer the peaks at their height.
    crystalData[0] = level * 0.8;
    for (let i = 1; i < base.length; i += 1) {
      crystalData[i * 2] = lit(crystalFan[i], CRYSTAL_WIDTH);
    }
    crystalAttribute.needsUpdate = true;
  };

  return {
    busy: () => follower.holding() || voice > 0,
    update: (dt, moving) => {
      if (moving) {
        t += dt;
      }
      sing(dt);
      const spread = 0.85 + stage.macros.open * 0.5 + U.hit.value * 0.3;
      for (const [i, b] of base.entries()) {
        pv.copy(b.p).multiplyScalar(spread);
        pv.y += Math.sin(t * 0.7 + i) * 0.04;
        e.set(b.r.x + t * 0.12 * ((i % 3) - 1), b.r.y + t * 0.16, b.r.z);
        q.setFromEuler(e);
        sv.setScalar(b.s * (1 + crystalData[i * 2] * CRYSTAL_SWELL));
        m.compose(pv, q, sv);
        mesh.setMatrixAt(i, m);
      }
      mesh.instanceMatrix.needsUpdate = true;
      if (moving) {
        group.rotation.y += dt * 0.08;
      }
    },
  };
};

export default prisms;
