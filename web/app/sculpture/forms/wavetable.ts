// HBA-2X9: a wavetable as a landscape. Across is one cycle of the wave, deep is the frame, and the
// table morphs sine → saw → square from front to back. Slice sets how many harmonics the band
// limit lets through, Formant shifts the morph, Open the amplitude; a playhead scans the frames on
// the bar. A hand plays it: a press plays the frame under it, the scan line jumping there and the
// wave swelling around it; dragging deep scans the frames and dragging across sweeps the band
// limit, few harmonics at the left and all of them at the right. Let go and the note fades while
// the scan glides back to the bar. The landscape keeps its face to the player as the camera goes
// round.

import type { Node } from "three/webgpu";

import { followHand, handInGroup } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const W = 2.6;
const D = 1.9;
const HARMONICS = 14;
const FEW_HARMONICS = 2;
// The note: how fast it swells while held, how slowly it fades, how wide and high it swells.
const ATTACK = 14;
const RELEASE_TAU = 0.45;
const SWELL = 0.9;
const SWELL_WIDTH = 0.09;
// How long the scan takes to glide back to the bar once the note is let go.
const RETURN_TAU = 0.9;
const FOLLOW = 18;
const REST = 1e-3;

const wavetable: FormBuilder = ({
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
    Loop,
    float,
    vec3,
    mix,
    smoothstep,
    clamp,
    fract,
    sin,
    cos,
    abs,
    exp,
    pow,
    uniform,
    positionGeometry,
    PI,
    TWO_PI,
  } = TSL;
  const { displace, printIn, filmThickness, glassMaterial, wireMaterial } =
    helpers;
  const violet = vec3(0.6, 0.36, 1);
  const cyan = vec3(0.22, 0.91, 1);
  const frame = positionGeometry.z.div(D).add(0.5);
  // The hand's frame and band limit, how much they hold the table rather than the bar, and the
  // note's level.
  const handFrame = uniform(0.5);
  const handLimit = uniform(HARMONICS);
  const share = uniform(0);
  const voice = uniform(0);
  const playhead = mix(fract(U.bars.mul(0.25)), handFrame, share);
  const swellAt = (f: Node<"float">): Node<"float"> =>
    exp(f.sub(playhead).div(SWELL_WIDTH).pow(2).negate()).mul(voice);

  // The table's height at a point of the plane: across is the wave's phase, deep is its frame.
  const heightAt = Fn(([p]: [Node<"vec3">]) => {
    const ph = p.x.div(W).add(0.5).add(U.time.mul(0.06)).mul(TWO_PI);
    const saw = float(0).toVar();
    const square = float(0).toVar();
    const limit = mix(
      mix(float(3), float(HARMONICS), U.slice),
      handLimit,
      share
    );
    Loop(HARMONICS, ({ i }) => {
      const k = i.toFloat().add(1);
      // Each harmonic fades in as the band limit passes it, so the table never steps.
      const g = float(1)
        .sub(smoothstep(limit.sub(0.5), limit.add(0.5), k))
        .div(k);
      const s = sin(ph.mul(k)).mul(g);
      saw.addAssign(s);
      square.addAssign(s.mul(fract(k.mul(0.5)).mul(2)));
    });
    const m = clamp(p.z.div(D).add(0.5).add(U.formant.sub(0.5).mul(0.7)), 0, 1);
    const sine = sin(ph);
    const w = mix(
      mix(sine, saw.mul(2 / Math.PI), smoothstep(0, 0.5, m)),
      square.mul(4 / Math.PI),
      smoothstep(0.5, 1, m)
    );
    const r = TSL.length(p.xz);
    const ring = sin(r.mul(11).sub(U.hit.mul(12)))
      .mul(U.hit)
      .mul(0.09);
    const swell = swellAt(p.z.div(D).add(0.5)).mul(SWELL).add(1);
    return w
      .mul(mix(float(0.1), float(0.32), U.open))
      .mul(swell)
      .add(ring);
  });
  const { position, shaded } = displace((p) => vec3(0, heightAt(p), 0));

  const mat = glassMaterial({
    color: 0x9a_9c_c0,
    roughness: 0.24,
    side: THREE.DoubleSide,
  });
  mat.positionNode = shaded;
  mat.iridescenceThicknessNode = filmThickness(200, 900);
  const seam = printIn(mat, solid);
  const scan = exp(frame.sub(playhead).div(0.012).pow(2).negate());
  const frames = pow(abs(cos(frame.mul(PI.mul(24)))), float(90));
  mat.emissiveNode = mix(violet, cyan, frame)
    .mul(
      scan
        .mul(voice.mul(3).add(2.4))
        .add(frames.mul(0.9))
        .add(swellAt(frame).mul(0.5))
        .add(0.02)
    )
    .add(accent.mul(seam.mul(1.6)))
    .add(cyan.mul(U.hit.mul(0.4)));
  const surface = new THREE.Mesh(
    new THREE.PlaneGeometry(W, D, 192, 48).rotateX(-Math.PI / 2),
    mat
  );
  const wire = new THREE.Mesh(
    new THREE.PlaneGeometry(W, D, 64, 16).rotateX(-Math.PI / 2),
    wireMaterial(violet, wireOpacity)
  );
  wire.material.positionNode = position;
  surface.frustumCulled = false;
  wire.frustumCulled = false;
  group.add(surface, wire);
  group.scale.setScalar(0.94);

  const up = new THREE.Vector3(0, 1, 0);
  const yaw = new THREE.Quaternion();
  const pose = new THREE.Quaternion().setFromEuler(
    new THREE.Euler(0.62, -0.42, 0)
  );
  let azimuth = 0;
  surface.onBeforeRender = (_renderer, _scene, camera) => {
    azimuth = Math.atan2(camera.position.x, camera.position.z);
  };

  const follower = followHand(hand, stage, id);
  const toGroup = new THREE.Quaternion();
  const point = new THREE.Vector3();
  const flick = new THREE.Vector3();
  const eye = new THREE.Vector3();

  // Where the eye's line through the hand meets the table: its frame (0 front, 1 back) and how far
  // across (0 left, 1 right), each held to the table.
  const readTable = (): [number, number] | null => {
    handInGroup(hand, group, toGroup, point, flick, eye);
    if (Math.abs(eye.y) < 0.08) {
      return null;
    }
    const t = -point.y / eye.y;
    const across = (point.x + t * eye.x) / W + 0.5;
    const deep = (point.z + t * eye.z) / D + 0.5;
    return [Math.min(1, Math.max(0, deep)), Math.min(1, Math.max(0, across))];
  };

  const aim = (follow: number): void => {
    const at = readTable();
    if (!at) {
      return;
    }
    const [deep, across] = at;
    handFrame.value += (deep - handFrame.value) * follow;
    const limit = FEW_HARMONICS + (HARMONICS - FEW_HARMONICS) * across;
    handLimit.value += (limit - handLimit.value) * follow;
  };

  const play = (dt: number): void => {
    const now = follower.step();
    if (now.pressed) {
      if (share.value < REST) {
        handFrame.value = fract01(U.bars.value * 0.25);
        handLimit.value = 3 + (HARMONICS - 3) * U.slice.value;
      }
      aim(1);
    }
    if (now.held) {
      aim(1 - Math.exp(-FOLLOW * dt));
      share.value = 1;
      voice.value += (1 - voice.value) * (1 - Math.exp(-ATTACK * dt));
    } else {
      voice.value *= Math.exp(-dt / RELEASE_TAU);
      share.value *= Math.exp(-dt / RETURN_TAU);
      if (voice.value < REST) {
        voice.value = 0;
      }
      if (share.value < REST) {
        share.value = 0;
      }
    }
    if (now.hit) {
      voice.value = 1;
      follower.flash(0.2);
    }
  };

  return {
    busy: () => follower.holding() || voice.value > 0 || share.value > 0,
    update: (dt) => {
      yaw.setFromAxisAngle(up, azimuth);
      group.quaternion.copy(yaw).multiply(pose);
      play(dt);
    },
  };
};

const fract01 = (x: number): number => x - Math.floor(x);

export default wavetable;
