// What a form that plays its own gesture reads of the stage's hand: its own presses and what they
// did since the last frame, and the hand in the form's own frame. Types only, so Node tests can
// still load the registry.

import type { Group, Quaternion, Vector3 } from "three/webgpu";

import type { SculptureStageState, StageHand } from "./index.ts";

// The dock's Hit raises stage.hit to 1; a change of form raises it only to 0.36, which isn't one.
const HIT_JUMP = 0.5;

// Since the last frame. Only a press begun on this form counts (StageHand.form), so the form
// fading out of the reel ignores one made on the next.
export interface HandStep {
  // A press of its own is down now.
  readonly held: boolean;
  readonly pressed: boolean;
  // Let go; a press the page took for a scroll ends without a release.
  readonly released: boolean;
  readonly tapped: boolean;
  // The dock's Hit.
  readonly hit: boolean;
}

export interface HandFollower {
  // Call once a frame, before the form moves.
  readonly step: () => HandStep;
  readonly holding: () => boolean;
  // Lights the stage (stage.hit) without the next frame reading it as the dock's Hit.
  readonly flash: (level: number) => void;
}

export const followHand = (
  hand: StageHand,
  stage: SculptureStageState,
  id: string
): HandFollower => {
  let seenPresses = hand.presses;
  let seenReleases = hand.releases;
  let seenTaps = hand.taps;
  let lastHit = stage.hit;
  let mine = false;
  const holding = (): boolean => mine && hand.down;
  return {
    flash: (level) => {
      stage.hit = Math.max(stage.hit, level);
      lastHit = Math.max(lastHit, stage.hit);
    },
    holding,
    step: () => {
      const pressed = hand.presses !== seenPresses;
      if (pressed) {
        seenPresses = hand.presses;
        mine = hand.form === id;
      }
      const released = hand.releases !== seenReleases;
      const tapped = hand.taps !== seenTaps;
      const hit = stage.hit > lastHit + HIT_JUMP;
      seenReleases = hand.releases;
      seenTaps = hand.taps;
      lastHit = stage.hit;
      return {
        held: holding(),
        hit,
        pressed: pressed && mine,
        released: released && mine,
        tapped: tapped && mine,
      };
    },
  };
};

// The hand in a group's own frame, its position, rotation and uniform scale undone: where it
// points, how fast it moves, and the way to the camera. `turn` is scratch.
export const handInGroup = (
  hand: StageHand,
  group: Group,
  turn: Quaternion,
  point: Vector3,
  velocity: Vector3,
  eye: Vector3
): void => {
  turn.copy(group.quaternion).invert();
  const scale = group.scale.x || 1;
  point
    .copy(hand.point)
    .sub(group.position)
    .applyQuaternion(turn)
    .divideScalar(scale);
  velocity.copy(hand.velocity).applyQuaternion(turn).divideScalar(scale);
  eye.copy(hand.eye).applyQuaternion(turn);
};

// How far p lies from the point as the eye sees it: squared, across the eye's line.
export const acrossEyeSq = (
  p: Vector3,
  point: Vector3,
  eye: Vector3
): number => {
  const x = p.x - point.x;
  const y = p.y - point.y;
  const z = p.z - point.z;
  const along = x * eye.x + y * eye.y + z * eye.z;
  return x * x + y * y + z * z - along * along;
};
