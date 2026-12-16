// Delaunay: twenty-four crystalline Voronoi facet prisms tessellating a floating glacial mosaic plane,
// encircled by a luminous orbital ring whose elevation ripples smoothly as acoustic grains bloom.
// A hand plays the terrain: a press plays a grain on the facet under it, which blooms up and
// lights while a ripple runs out through its neighbours and the ring lifts where it is nearest.
// Held, the facet under the hand keeps scattering grains, and dragging carries the cloud across
// the mosaic. The mosaic tilts its face to the player as the camera goes round.

import type { Node } from "three/webgpu";

import { followHand, handInGroup } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const CELL_COUNT = 24;
// The facets' tops, where the hand meets the mosaic.
const PLANE_Y = 0.1;
// A press farther than this from every facet plays none.
const REACH = 0.42;
// Grains sounding at once, how many a held press scatters a second, and how long one lasts.
const GRAINS = 24;
const GRAIN_RATE = 9;
const GRAIN_LIFE = 1.4;
// A grain's bloom on its own facet, and the ripple it sends through the rest.
const BLOOM_TAU = 0.28;
const RIPPLE_SPEED = 1.6;
const RIPPLE_WIDTH = 0.12;
const RIPPLE_TAU = 0.4;
const RIPPLE_GAIN = 0.45;
const BLOOM_LIFT = 0.22;
const MAX_BLOOM = 1.4;
// Where the ring lifts, how far round it reaches, and how soon it settles.
const RING_RADIUS = 1.06;
const RING_LIFT = 0.07;
const RING_REACH = 0.55;
const RING_TAU = 0.45;
const TILT = 0.42;
const HIT_POWER = 1.2;
const REST = 1e-3;

interface Grain {
  cell: number;
  age: number;
  power: number;
}

const voronoi: FormBuilder = ({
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
    exp,
    atan,
    fract,
    uniform,
    instanceIndex,
    instancedDynamicBufferAttribute,
    positionLocal,
    TWO_PI,
  } = TSL;
  const { deform, printIn, filmThickness, glassMaterial, wireMaterial } =
    helpers;

  const teal = vec3(0.16, 0.86, 0.82);
  const ice = vec3(0.68, 0.95, 0.98);
  const idx = instanceIndex.toFloat();
  const norm = idx.div(CELL_COUNT - 1);

  // Per facet, how far its grains bloom it now.
  const bloomData = new Float32Array(CELL_COUNT);
  const bloomAttribute = new THREE.InstancedBufferAttribute(bloomData, 1);
  const bloom = instancedDynamicBufferAttribute<"float">(
    bloomAttribute,
    "float"
  );
  const ringLift = uniform(0);
  const ringAngle = uniform(0);

  const displace = Fn(() => {
    const orbit = sin(
      norm.mul(TWO_PI.mul(2)).add(U.bars.mul(TWO_PI.div(4)))
    ).mul(mix(float(0.08), float(0.28), U.open));
    const grainLift = cos(
      norm.mul(TWO_PI.mul(3)).sub(U.time.mul(1.6)).add(U.formant.mul(TWO_PI))
    )
      .mul(mix(float(0.05), float(0.18), U.slice))
      .add(U.hit.mul(0.16))
      .add(bloom.mul(BLOOM_LIFT));
    const shimmer = sin(positionLocal.x.mul(9).add(U.time.mul(2.1)))
      .mul(U.chaos)
      .mul(0.025);
    return vec3(shimmer, orbit.add(grainLift), shimmer.mul(-0.6));
  })();

  const pos = deform(positionLocal.add(displace));
  const mat = glassMaterial({
    color: 0xd8_f6_f4,
    flatShading: true,
    roughness: 0.12,
  });
  mat.positionNode = pos;
  mat.iridescenceThicknessNode = filmThickness(280, 740);
  const seam = printIn(mat, solid);
  const glowTint = mix(teal, ice, norm);
  mat.emissiveNode = glowTint
    .mul(abs(displace.y).mul(1.6).add(0.08))
    .add(accent.mul(seam.mul(1.5)))
    .add(ice.mul(U.hit.mul(0.4)))
    .add(ice.mul(bloom.mul(3.2)));

  const cellGeo = new THREE.CylinderGeometry(0.15, 0.17, 0.22, 6, 1);
  const cells = new THREE.InstancedMesh(cellGeo, mat, CELL_COUNT);
  const wire = new THREE.InstancedMesh(
    new THREE.CylinderGeometry(0.15, 0.17, 0.22, 6, 1),
    wireMaterial(teal, wireOpacity),
    CELL_COUNT
  );
  wire.material.positionNode = pos;

  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const euler = new THREE.Euler();
  const s = new THREE.Vector3();
  const v = new THREE.Vector3();
  const golden = Math.PI * (3 - Math.sqrt(5));
  const cellX: number[] = [];
  const cellZ: number[] = [];
  for (let i = 0; i < CELL_COUNT; i += 1) {
    const r = 0.22 + 0.72 * Math.sqrt((i + 0.5) / CELL_COUNT);
    const theta = i * golden;
    const x = Math.cos(theta) * r;
    const z = Math.sin(theta) * r * 0.86;
    cellX.push(x);
    cellZ.push(z);
    const scaleH = 0.55 + 0.95 * (1 - r * 0.55);
    v.set(x, -0.06 + (scaleH - 0.8) * 0.12, z);
    euler.set(0, theta * 0.5, 0);
    q.setFromEuler(euler);
    s.set(
      0.85 + 0.28 * (i % 3) * 0.4,
      scaleH,
      0.85 + 0.28 * ((i + 1) % 3) * 0.4
    );
    m.compose(v, q, s);
    cells.setMatrixAt(i, m);
  }
  wire.instanceMatrix = cells.instanceMatrix;

  // The ring lies in its own xy plane, turned flat: its local −z is up, and its angle round is the
  // mosaic's atan(z, x).
  const ringAt = (): Node<"float"> => {
    const off = abs(
      fract(
        atan(positionLocal.y, positionLocal.x)
          .sub(ringAngle)
          .div(TWO_PI)
          .add(0.5)
      ).sub(0.5)
    ).mul(TWO_PI);
    return exp(off.div(RING_REACH).pow(2).negate()).mul(ringLift);
  };
  const ringMat = new THREE.MeshStandardNodeMaterial({
    color: 0x10_14_16,
    metalness: 0.6,
    roughness: 0.16,
  });
  const ringNear = ringAt();
  ringMat.positionNode = positionLocal.sub(vec3(0, 0, ringNear.mul(RING_LIFT)));
  ringMat.emissiveNode = accent
    .mul(float(0.65).add(U.hit.mul(0.8)).add(printIn(ringMat, solid)))
    .add(ice.mul(ringNear.mul(2.6)));
  const ring = new THREE.Mesh(
    new THREE.TorusGeometry(RING_RADIUS, 0.018, 10, 192),
    ringMat
  );
  ring.rotation.x = Math.PI * 0.5;
  ring.position.y = 0.14;

  group.add(cells, wire, ring);

  const up = new THREE.Vector3(0, 1, 0);
  const xAxis = new THREE.Vector3(1, 0, 0);
  const yaw = new THREE.Quaternion();
  const tilt = new THREE.Quaternion().setFromAxisAngle(xAxis, TILT);
  let azimuth = 0;
  cells.onBeforeRender = (_renderer, _scene, camera) => {
    azimuth = Math.atan2(camera.position.x, camera.position.z);
  };

  const follower = followHand(hand, stage, id);
  const toGroup = new THREE.Quaternion();
  const point = new THREE.Vector3();
  const flick = new THREE.Vector3();
  const eye = new THREE.Vector3();
  const grains: Grain[] = Array.from({ length: GRAINS }, () => ({
    age: GRAIN_LIFE,
    cell: 0,
    power: 0,
  }));
  let nextGrain = 0;
  let owed = 0;

  // The facet under the hand, along the eye's line through it to the facets' tops, or -1.
  const cellUnderHand = (): number => {
    handInGroup(hand, group, toGroup, point, flick, eye);
    const t = Math.abs(eye.y) > 0.12 ? (PLANE_Y - point.y) / eye.y : 0;
    const x = point.x + t * eye.x;
    const z = point.z + t * eye.z;
    let best = -1;
    let bestSq = REACH * REACH;
    for (let i = 0; i < CELL_COUNT; i += 1) {
      const dSq = (cellX[i] - x) ** 2 + (cellZ[i] - z) ** 2;
      if (dSq < bestSq) {
        best = i;
        bestSq = dSq;
      }
    }
    return best;
  };

  const playGrain = (cell: number, power: number): void => {
    if (cell < 0) {
      return;
    }
    const grain = grains[nextGrain];
    nextGrain = (nextGrain + 1) % GRAINS;
    grain.cell = cell;
    grain.age = 0;
    grain.power = power;
    ringAngle.value = Math.atan2(cellZ[cell], cellX[cell]);
    ringLift.value = Math.min(1, ringLift.value + 0.45 * power);
    follower.flash(0.05 + 0.08 * power);
  };

  const stepHand = (dt: number): void => {
    const now = follower.step();
    if (now.pressed) {
      playGrain(cellUnderHand(), 1);
      owed = 0;
    } else if (now.held) {
      owed += dt * GRAIN_RATE;
      if (owed >= 1) {
        owed -= 1;
        // A cloud's grains vary, as a granular engine's do.
        playGrain(cellUnderHand(), 0.55 + 0.35 * Math.random());
      }
    }
    if (now.hit) {
      playGrain(0, HIT_POWER);
    }
  };

  const stepGrains = (dt: number): void => {
    bloomData.fill(0);
    for (const grain of grains) {
      if (grain.age >= GRAIN_LIFE) {
        continue;
      }
      grain.age = Math.min(GRAIN_LIFE, grain.age + dt);
      const { age, cell, power } = grain;
      const front = age * RIPPLE_SPEED;
      const ripple = power * RIPPLE_GAIN * Math.exp(-age / RIPPLE_TAU);
      for (let i = 0; i < CELL_COUNT; i += 1) {
        if (i === cell) {
          bloomData[i] += power * Math.exp(-age / BLOOM_TAU);
          continue;
        }
        const d = Math.hypot(cellX[i] - cellX[cell], cellZ[i] - cellZ[cell]);
        const off = (d - front) / RIPPLE_WIDTH;
        bloomData[i] += ripple * Math.exp(-off * off);
      }
    }
    for (let i = 0; i < CELL_COUNT; i += 1) {
      bloomData[i] = Math.min(MAX_BLOOM, bloomData[i]);
    }
    bloomAttribute.needsUpdate = true;
    ringLift.value *= Math.exp(-dt / RING_TAU);
    if (ringLift.value < REST) {
      ringLift.value = 0;
    }
  };

  return {
    busy: () =>
      follower.holding() ||
      ringLift.value > 0 ||
      grains.some((grain) => grain.age < GRAIN_LIFE),
    update: (dt) => {
      yaw.setFromAxisAngle(up, azimuth + Math.sin(U.time.value * 0.19) * 0.22);
      group.quaternion.copy(yaw).multiply(tilt);
      stepHand(dt);
      stepGrains(dt);
    },
  };
};

export default voronoi;
