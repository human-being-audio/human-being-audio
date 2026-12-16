// Cutline: a vowel-rippled tube around a ring that never moves. Formant moves the ripple's lobes
// between front and back vowels, Open deepens them, Slice adds the fine step ripple. A hand plays
// it as the plug-in's grid: the tube is sixteen steps round, a bead on the inner ring is the
// playhead going round once a bar, and every set step punches the tube out as the bead passes.
// A tap sets or clears the step under it; a drag paints steps on, or wipes them when it starts on
// one already set. The ring turns its face to the player as the camera goes round.

import type { Node } from "three/webgpu";

import { followHand, handInGroup } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const MAJOR = 1.02;
const STEPS = 16;
// The beat the ring starts with.
const START_BEAT = [0, 4, 7, 10, 12] as const;
// A press counts as on the tube this far either side of its centre line.
const REACH = 0.42;
// How long the loop keeps playing after the last touch while the stage is frozen.
const PLAY_AFTER = 8;
// A step's pad: how fast it lights, and how hard and long a played step punches.
const LIGHT_RATE = 14;
const PUNCH_TAU = 0.14;
const PUNCH_DEPTH = 0.13;
const SET_DEPTH = 0.025;
const TILT = -1.05;
const FALLBACK_BPM = 120;
const REST = 1e-3;

const tube: FormBuilder = ({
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
    floor,
    fract,
    sin,
    exp,
    atan,
    min,
    uniform,
    uniformArray,
    mx_noise_float,
    positionGeometry,
    TWO_PI,
  } = TSL;
  const { displace, printIn, filmThickness, glassMaterial, wireMaterial } =
    helpers;
  const amber = vec3(0.96, 0.62, 0.2);
  const white = vec3(1, 0.96, 0.9);
  const ember = vec3(1, 0.42, 0.06);
  const FRONT = [1.1, 9.2, 12, 14, 18] as const;
  const BACK = [1.3, 3.2, 9.4, 13, 18] as const;
  const AMP = [0.075, 0.055, 0.04, 0.03, 0.022] as const;

  // Per step: how lit it shows (set or not, eased), and how hard it punches now.
  const lit: number[] = Array.from({ length: STEPS }, () => 0);
  const punch: number[] = Array.from({ length: STEPS }, () => 0);
  const litNode = uniformArray<"float">(lit, "float");
  const punchNode = uniformArray<"float">(punch, "float");
  // Where the playhead is round the loop (0–1, in the tube's own turn), and the tube's turn.
  const play = uniform(0);
  const tubeTurn = uniform(0);

  // Which step a point of the tube is in, and how far across its pad (0 at the gaps, 1 inside).
  const stepAt = (
    p: Node<"vec3">
  ): { index: Node<"uint">; pad: Node<"float"> } => {
    const s = fract(atan(p.y, p.x).div(TWO_PI).add(1)).mul(STEPS);
    const within = fract(s);
    return {
      index: min(floor(s), float(STEPS - 1)).toUint(),
      pad: smoothstep(0.06, 0.24, within).mul(
        float(1).sub(smoothstep(0.76, 0.94, within))
      ),
    };
  };

  const rippleAt = Fn(([p]: [Node<"vec3">]) => {
    const u = atan(p.y, p.x);
    let r: Node<"float"> = float(0);
    for (let j = 0; j < 5; j += 1) {
      const kf = mix(float(FRONT[j]), float(BACK[j]), U.formant);
      const k0 = floor(kf);
      const w = fract(kf);
      const ph = U.time.mul(0.45 + j * 0.25);
      r = r.add(
        mix(sin(u.mul(k0).add(ph)), sin(u.mul(k0.add(1)).add(ph)), w).mul(
          AMP[j]
        )
      );
    }
    r = r.mul(mix(float(0.55), float(1.7), U.open));
    r = r.add(
      sin(u.mul(floor(mix(float(16), float(40), U.slice))).sub(U.time.mul(1.2)))
        .mul(0.018)
        .mul(U.slice.add(0.2))
    );
    r = r.add(
      mx_noise_float(
        p.mul(2.2).add(vec3(U.seed.mul(9), 0, U.time.mul(0.5)))
      ).mul(U.chaos.mul(0.17))
    );
    const { index, pad } = stepAt(p);
    r = r.add(
      pad.mul(
        litNode
          .element(index)
          .mul(SET_DEPTH)
          .add(punchNode.element(index).mul(PUNCH_DEPTH))
      )
    );
    return r.mul(float(1).add(U.hit.mul(0.9)));
  });
  const ripple = rippleAt(positionGeometry);
  // The ripple pushes along the torus's own normal, away from the ring through its tube.
  const { position, shaded } = displace((p) =>
    TSL.normalize(p.sub(vec3(TSL.normalize(p.xy).mul(MAJOR), 0))).mul(
      rippleAt(p)
    )
  );
  const mat = glassMaterial({
    color: 0xf3_e9_dc,
    metalness: 0.72,
    roughness: 0.15,
  });
  mat.positionNode = shaded;
  mat.iridescenceThicknessNode = filmThickness(300, 860);
  const seam = printIn(mat, solid);
  const here = stepAt(positionGeometry);
  mat.emissiveNode = amber
    .mul(smoothstep(0.07, 0.18, ripple).mul(0.3))
    .add(ember.mul(here.pad.mul(litNode.element(here.index)).mul(1.8)))
    .add(white.mul(here.pad.mul(punchNode.element(here.index)).mul(3)))
    .add(accent.mul(seam.mul(1.6)));
  const body = new THREE.Mesh(
    new THREE.TorusGeometry(MAJOR, 0.24, 40, 320),
    mat
  );
  const bodyWire = new THREE.Mesh(
    new THREE.TorusGeometry(MAJOR, 0.24, 12, 96),
    wireMaterial(amber, wireOpacity)
  );
  bodyWire.material.positionNode = position;

  const subMat = new THREE.MeshStandardNodeMaterial({
    color: 0x0a_0d_12,
    metalness: 0.4,
    roughness: 0.35,
  });
  const subSeam = printIn(subMat, solid);
  // The playhead: a bead of light running round the ring that never moves.
  const behind = fract(
    atan(positionGeometry.y, positionGeometry.x)
      .sub(tubeTurn)
      .div(TWO_PI)
      .sub(play)
      .add(1.5)
  ).sub(0.5);
  const bead = exp(behind.div(0.03).pow(2).negate());
  subMat.emissiveNode = accent
    .mul(float(0.9).add(subSeam))
    .add(white.mul(bead.mul(6)));
  const sub = new THREE.Mesh(
    new THREE.TorusGeometry(0.5, 0.032, 12, 192),
    subMat
  );
  group.add(body, bodyWire, sub);

  const up = new THREE.Vector3(0, 1, 0);
  const yaw = new THREE.Quaternion();
  const tilt = new THREE.Quaternion().setFromAxisAngle(
    new THREE.Vector3(1, 0, 0),
    TILT
  );
  let azimuth = 0;
  body.onBeforeRender = (_renderer, _scene, camera) => {
    azimuth = Math.atan2(camera.position.x, camera.position.z);
  };
  const face = (): void => {
    yaw.setFromAxisAngle(up, azimuth);
    group.quaternion.copy(yaw).multiply(tilt);
  };
  face();

  const pattern: boolean[] = Array.from({ length: STEPS }, () => false);
  for (const step of START_BEAT) {
    pattern[step] = true;
    lit[step] = 1;
  }

  const follower = followHand(hand, stage, id);
  const toGroup = new THREE.Quaternion();
  const point = new THREE.Vector3();
  const flick = new THREE.Vector3();
  const eye = new THREE.Vector3();
  let painting = true;
  let lastPainted = -1;
  let sinceTouch = PLAY_AFTER;
  let lastStep = -1;

  // The step under the hand, where the eye's line through it meets the ring's plane, or -1.
  const stepUnderHand = (): number => {
    handInGroup(hand, group, toGroup, point, flick, eye);
    if (Math.abs(eye.z) < 0.08) {
      return -1;
    }
    const t = -point.z / eye.z;
    const x = point.x + t * eye.x;
    const y = point.y + t * eye.y;
    if (Math.abs(Math.hypot(x, y) - MAJOR) > REACH) {
      return -1;
    }
    const turn = (Math.atan2(y, x) - body.rotation.z) / (Math.PI * 2);
    return Math.min(STEPS - 1, Math.floor((((turn % 1) + 1) % 1) * STEPS));
  };

  const edit = (): void => {
    const now = follower.step();
    if (now.pressed) {
      const step = stepUnderHand();
      if (step >= 0) {
        painting = !pattern[step];
        pattern[step] = painting;
        lastPainted = step;
        sinceTouch = 0;
      } else {
        lastPainted = -1;
      }
    } else if (now.held && lastPainted >= 0) {
      const step = stepUnderHand();
      if (step >= 0 && step !== lastPainted) {
        pattern[step] = painting;
        lastPainted = step;
      }
      sinceTouch = 0;
    }
    if (now.hit) {
      for (let k = 0; k < STEPS; k += 1) {
        if (pattern[k]) {
          punch[k] = 1;
        }
      }
      sinceTouch = 0;
    }
  };

  const playLoop = (dt: number, moving: boolean): void => {
    sinceTouch += dt;
    if (moving || sinceTouch < PLAY_AFTER) {
      const bpm = stage.bpm > 0 ? stage.bpm : FALLBACK_BPM;
      play.value = (play.value + (dt * bpm) / 240) % 1;
    }
    const step = Math.min(STEPS - 1, Math.floor(play.value * STEPS));
    if (step !== lastStep) {
      lastStep = step;
      if (pattern[step]) {
        punch[step] = 1;
        follower.flash(0.06);
      }
    }
    const light = 1 - Math.exp(-LIGHT_RATE * dt);
    const fade = Math.exp(-dt / PUNCH_TAU);
    for (let k = 0; k < STEPS; k += 1) {
      lit[k] += ((pattern[k] ? 1 : 0) - lit[k]) * light;
      punch[k] = punch[k] * fade < REST ? 0 : punch[k] * fade;
    }
  };

  return {
    busy: () =>
      follower.holding() ||
      sinceTouch < PLAY_AFTER ||
      punch.some((level) => level > 0) ||
      lit.some((level, k) => Math.abs(level - (pattern[k] ? 1 : 0)) > REST),
    update: (dt, moving) => {
      if (moving) {
        body.rotation.z += dt * 0.1;
        bodyWire.rotation.z = body.rotation.z;
      }
      tubeTurn.value = body.rotation.z;
      face();
      edit();
      playLoop(dt, moving);
    },
  };
};

export default tube;
