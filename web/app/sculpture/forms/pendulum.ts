// Hitglide: sixteen accelerating ballistic hit pillars compressing along a parabolic rhythm-to-pitch
// arc across a glowing cyan 30 Hz fusion horizon, terminating in a vertical Beat-1 lock bar.
// A hand plays it as the plug-in does a rhythm: a press drops a glowing ball onto the pillar under
// it, and the ball hops right along the pillar tops, each hop shorter than the last, so its hits
// speed up until they fuse into a tone, flashing the fusion horizon, and it locks into the Beat-1
// bar. Each pillar it lands on lights and gives. Holding drops another every beat.

import type { Mesh, UniformNode } from "three/webgpu";

import { followHand, handInGroup } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const PILLAR_COUNT = 16;
// Gravity as the eye sees it (units/s²), and how much shorter each hop is than the one before.
const GRAVITY = 12;
const SHRINK = 0.8;
// The first pillar's hop lasts this share of a beat at the plug-in's tempo.
const FIRST_HOP_BEATS = 0.8;
const HOP_MIN = 0.28;
const HOP_MAX = 0.55;
// Hops this short (s) have fused into a tone: the ball has crossed the fusion horizon.
const FUSE_HOP = 0.07;
const BALLS = 8;
const BALL_RADIUS = 0.06;
// A ball let go below a pillar's top falls from this far above it, and from no higher than this.
const DROP_LIFT = 0.3;
const DROP_CEILING = 0.9;
const HIT_DROP = 0.45;
const LOCK_X = 1.04 - 0.034 - BALL_RADIUS;
const BURST = 0.22;
// A pillar a ball lands on gives like a spring, and its light fades.
const DIP_KICK = 1.3;
const DIP_K = 300;
const DIP_C = 15;
const FLASH_FADE = 5;
const REST = 1e-3;

const lerp = (a: number, b: number, t: number): number => a + (b - a) * t;

interface Ball {
  readonly mesh: Mesh;
  readonly heat: UniformNode<"float">;
  readonly fade: UniformNode<"float">;
  live: boolean;
  // The pillar it is falling onto (falling) or left from; PILLAR_COUNT − 1 hops into the lock.
  at: number;
  falling: boolean;
  t: number;
  hop: number;
  x0: number;
  y0: number;
  fused: boolean;
  // Seconds since it locked into the Beat-1 bar; below 0 while it plays.
  burst: number;
}

const pendulum: FormBuilder = ({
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
    instancedDynamicBufferAttribute,
    positionLocal,
    TWO_PI,
  } = TSL;
  const { deform, printIn, filmThickness, glassMaterial, wireMaterial } =
    helpers;

  const crimson = vec3(0.95, 0.28, 0.34);
  const cyan = vec3(0.2, 0.84, 0.94);
  const white = vec3(1, 0.95, 0.9);
  const idx = instanceIndex.toFloat();
  const norm = idx.div(PILLAR_COUNT - 1);

  // Per pillar: how bright a landing left it, and how far it gives under one.
  const landData = new Float32Array(PILLAR_COUNT * 2);
  const landAttribute = new THREE.InstancedBufferAttribute(landData, 2);
  const landing = instancedDynamicBufferAttribute<"vec2">(
    landAttribute,
    "vec2"
  );
  const lockFlash = uniform(0);
  const fuseFlash = uniform(0);

  const displace = Fn(() => {
    const wave = sin(
      norm.mul(TWO_PI.mul(3)).sub(U.bars.mul(TWO_PI.div(2)))
    ).mul(mix(float(0.03), float(0.18), U.slice));
    const lift = norm
      .mul(norm)
      .mul(mix(float(0.16), float(0.42), U.open).add(U.hit.mul(0.24)))
      .add(wave)
      .sub(landing.y);
    const shimmer = cos(
      positionLocal.y.mul(10).add(U.time.mul(2.2)).add(norm.mul(TWO_PI))
    )
      .mul(U.chaos)
      .mul(0.035);
    return vec3(
      shimmer,
      lift.mul(positionLocal.y.add(0.5)),
      sin(norm.mul(TWO_PI).add(U.formant.mul(TWO_PI))).mul(0.04)
    );
  })();

  const pos = deform(positionLocal.add(displace));
  const mat = glassMaterial({
    color: 0xf6_ec_ec,
    flatShading: true,
    roughness: 0.14,
  });
  mat.positionNode = pos;
  mat.iridescenceThicknessNode = filmThickness(220, 740);
  const seam = printIn(mat, solid);
  const tint = mix(crimson, cyan, norm.mul(norm));
  mat.emissiveNode = tint
    .mul(abs(displace.y).mul(1.9).add(0.08))
    .add(mix(tint, white, 0.5).mul(landing.x.mul(2.4)))
    .add(accent.mul(seam.mul(1.5)))
    .add(crimson.mul(U.hit.mul(0.45)));

  const pillarGeo = new THREE.BoxGeometry(0.056, 0.78, 0.28, 2, 12, 4);
  const pillars = new THREE.InstancedMesh(pillarGeo, mat, PILLAR_COUNT);
  const wire = new THREE.InstancedMesh(
    new THREE.BoxGeometry(0.056, 0.78, 0.28, 1, 5, 2),
    wireMaterial(crimson, wireOpacity),
    PILLAR_COUNT
  );
  wire.material.positionNode = pos;

  // Compress horizontal spacing geometrically (ballistic acceleration toward Beat 1 on the right)
  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const s = new THREE.Vector3();
  const v = new THREE.Vector3();
  const pillarX: number[] = [];
  const restTop: number[] = [];
  for (let i = 0; i < PILLAR_COUNT; i += 1) {
    const t = i / (PILLAR_COUNT - 1);
    const compressed = 1 - (1 - t) ** 1.85;
    const x = (compressed - 0.5) * 1.92;
    const h = 0.28 + 0.78 * t ** 1.35;
    const y = -0.34 + h * 0.36;
    v.set(x, y, (i % 2) * 0.03 - 0.015);
    s.set(0.75 + 0.35 * (1 - t), h, 0.65 + 0.45 * t);
    m.compose(v, q, s);
    pillars.setMatrixAt(i, m);
    pillarX.push(x);
    restTop.push(y + 0.39 * h);
  }
  wire.instanceMatrix = pillars.instanceMatrix;

  // Cyan 30 Hz fusion horizon bar bisecting the pillars
  const horizonMat = new THREE.MeshStandardNodeMaterial({
    color: 0x0e_14_18,
    metalness: 0.45,
    roughness: 0.18,
  });
  horizonMat.emissiveNode = cyan.mul(
    float(0.65)
      .add(U.hit.mul(0.65))
      .add(fuseFlash.mul(1.8))
      .add(printIn(horizonMat, solid))
  );
  const horizonBar = new THREE.Mesh(
    new THREE.BoxGeometry(2.14, 0.028, 0.36),
    horizonMat
  );
  horizonBar.position.y = 0.04;

  // Monolithic Beat-1 boundary bar on the right edge
  const lockMat = new THREE.MeshStandardNodeMaterial({
    color: 0x16_10_12,
    metalness: 0.6,
    roughness: 0.16,
  });
  lockMat.emissiveNode = accent
    .mul(float(0.8).add(U.hit.mul(0.95)).add(printIn(lockMat, solid)))
    .add(white.mul(lockFlash.mul(2.4)));
  const lockBar = new THREE.Mesh(
    new THREE.BoxGeometry(0.068, 1.18, 0.36),
    lockMat
  );
  lockBar.position.set(1.04, 0.05, 0);

  // The balls a hand drops, hot crimson slowing to cyan as their hits fuse.
  const ballGeometry = new THREE.SphereGeometry(BALL_RADIUS, 20, 14);
  const balls: Ball[] = Array.from({ length: BALLS }, () => {
    const heat = uniform(0);
    const fade = uniform(1);
    const material = new THREE.MeshStandardNodeMaterial({
      metalness: 0,
      roughness: 0.3,
      transparent: true,
    });
    material.colorNode = vec3(0.04);
    const shown = fade.mul(solid);
    material.emissiveNode = mix(crimson, cyan, heat).mul(3.2).mul(shown);
    material.opacityNode = shown;
    const mesh = new THREE.Mesh(ballGeometry, material);
    mesh.visible = false;
    group.add(mesh);
    return {
      at: 0,
      burst: -1,
      fade,
      falling: false,
      fused: false,
      heat,
      hop: 0,
      live: false,
      mesh,
      t: 0,
      x0: 0,
      y0: 0,
    };
  });

  group.add(pillars, wire, horizonBar, lockBar);
  group.rotation.x = 0.16;
  let azimuth = 0;
  pillars.onBeforeRender = (_renderer, _scene, camera) => {
    azimuth = Math.atan2(camera.position.x, camera.position.z);
  };

  const follower = followHand(hand, stage, id);
  const toGroup = new THREE.Quaternion();
  const point = new THREE.Vector3();
  const flick = new THREE.Vector3();
  const eye = new THREE.Vector3();
  const flash = new Float32Array(PILLAR_COUNT);
  const dip = new Float32Array(PILLAR_COUNT);
  const dipV = new Float32Array(PILLAR_COUNT);
  let dropClock = 0;

  // Where a pillar's top stands now, as the shader lifts it.
  const topOf = (i: number): number => {
    const n = i / (PILLAR_COUNT - 1);
    const wave =
      Math.sin(n * 6 * Math.PI - U.bars.value * Math.PI) *
      lerp(0.03, 0.18, U.slice.value);
    const lift =
      n * n * (lerp(0.16, 0.42, U.open.value) + U.hit.value * 0.24) +
      wave -
      dip[i];
    return restTop[i] + lift * (restTop[i] + 0.5) + BALL_RADIUS;
  };

  const beat = (): number => 60 / (stage.bpm > 0 ? stage.bpm : 120);
  const hopTime = (from: number): number =>
    THREE.MathUtils.clamp(beat() * FIRST_HOP_BEATS, HOP_MIN, HOP_MAX) *
    SHRINK ** from;

  const nearestPillar = (x: number): number => {
    let best = 0;
    for (let i = 1; i < PILLAR_COUNT; i += 1) {
      if (Math.abs(pillarX[i] - x) < Math.abs(pillarX[best] - x)) {
        best = i;
      }
    }
    return best;
  };

  const drop = (pillar: number, height: number): void => {
    // A free ball, else the one furthest on: it was about to lock anyway.
    let [ball] = balls;
    for (const each of balls) {
      if (!each.live) {
        ball = each;
        break;
      }
      if (each.at > ball.at) {
        ball = each;
      }
    }
    const top = topOf(pillar);
    ball.at = pillar;
    ball.burst = -1;
    ball.falling = true;
    ball.fused = false;
    ball.live = true;
    ball.t = 0;
    ball.x0 = pillarX[pillar];
    ball.y0 = THREE.MathUtils.clamp(
      height,
      top + DROP_LIFT,
      top + DROP_CEILING
    );
    ball.fade.value = 1;
    ball.heat.value = 0;
    ball.mesh.scale.setScalar(1);
    ball.mesh.visible = true;
  };

  const dropUnderHand = (): void => {
    handInGroup(hand, group, toGroup, point, flick, eye);
    const t = Math.abs(eye.z) > 0.2 ? -point.z / eye.z : 0;
    drop(nearestPillar(point.x + t * eye.x), point.y + t * eye.y);
  };

  const land = (pillar: number): void => {
    flash[pillar] = 1;
    dipV[pillar] += DIP_KICK;
  };

  const takeOff = (ball: Ball, from: number): void => {
    ball.falling = false;
    ball.at = from;
    ball.t = 0;
    ball.hop = hopTime(from);
    ball.x0 = pillarX[from];
    ball.y0 = topOf(from);
    ball.heat.value = from / (PILLAR_COUNT - 1);
    if (!ball.fused && ball.hop < FUSE_HOP) {
      ball.fused = true;
      fuseFlash.value = 1;
    }
  };

  const lock = (ball: Ball): void => {
    ball.burst = 0;
    lockFlash.value = 1;
    follower.flash(0.3);
  };

  const fall = (ball: Ball): void => {
    const y = ball.y0 - 0.5 * GRAVITY * ball.t * ball.t;
    const top = topOf(ball.at);
    if (y <= top) {
      land(ball.at);
      takeOff(ball, ball.at);
      ball.mesh.position.set(ball.x0, top, 0);
      return;
    }
    ball.mesh.position.set(ball.x0, y, 0);
  };

  const hopOn = (ball: Ball): void => {
    const last = ball.at === PILLAR_COUNT - 1;
    const u = Math.min(1, ball.t / ball.hop);
    const toX = last ? LOCK_X : pillarX[ball.at + 1];
    const toY = last ? ball.y0 : topOf(ball.at + 1);
    const arc = 0.5 * GRAVITY * ball.hop * ball.hop * u * (1 - u);
    ball.mesh.position.set(
      lerp(ball.x0, toX, u),
      lerp(ball.y0, toY, u) + arc,
      0
    );
    if (u < 1) {
      return;
    }
    if (last) {
      lock(ball);
      return;
    }
    land(ball.at + 1);
    const spare = ball.t - ball.hop;
    takeOff(ball, ball.at + 1);
    ball.t = spare;
  };

  const stepBall = (ball: Ball, dt: number): void => {
    if (ball.burst >= 0) {
      ball.burst += dt;
      const u = Math.min(1, ball.burst / BURST);
      ball.mesh.scale.setScalar(1 + 2.5 * u);
      ball.fade.value = (1 - u) ** 2;
      ball.live = u < 1;
      ball.mesh.visible = ball.live;
      return;
    }
    ball.t += dt;
    if (ball.falling) {
      fall(ball);
    } else {
      hopOn(ball);
    }
  };

  const stepPillars = (dt: number): boolean => {
    let moving = false;
    for (let i = 0; i < PILLAR_COUNT; i += 1) {
      dipV[i] += (-DIP_K * dip[i] - DIP_C * dipV[i]) * dt;
      dip[i] += dipV[i] * dt;
      flash[i] *= Math.exp(-FLASH_FADE * dt);
      landData[i * 2] = flash[i];
      landData[i * 2 + 1] = dip[i];
      moving ||=
        flash[i] > REST || Math.abs(dip[i]) > REST || Math.abs(dipV[i]) > REST;
    }
    landAttribute.needsUpdate = true;
    lockFlash.value *= Math.exp(-6 * dt);
    fuseFlash.value *= Math.exp(-4 * dt);
    return moving;
  };

  let pillarsMoving = false;
  return {
    busy: () =>
      follower.holding() ||
      pillarsMoving ||
      lockFlash.value > REST ||
      fuseFlash.value > REST ||
      balls.some((ball) => ball.live),
    update: (dt, moving) => {
      group.rotation.set(
        0.16,
        azimuth - 0.22 + (moving ? Math.sin(U.time.value * 0.27) * 0.2 : 0),
        0,
        "YXZ"
      );
      const now = follower.step();
      if (now.pressed) {
        dropUnderHand();
        dropClock = 0;
      } else if (now.held) {
        dropClock += dt;
        if (dropClock >= beat()) {
          dropClock -= beat();
          dropUnderHand();
        }
      }
      if (now.hit) {
        drop(0, topOf(0) + HIT_DROP);
      }
      for (const ball of balls) {
        if (ball.live) {
          stepBall(ball, dt);
        }
      }
      pillarsMoving = stepPillars(dt);
    },
  };
};

export default pendulum;
