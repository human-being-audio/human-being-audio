// Afterbar: four voices on a sixteen-step drum, a piano roll wrapped round a music box's cylinder;
// each step lights as it passes the same playhead.
//
// A hand plays it as one. Dragging turns the drum by hand, lighting the notes it scrubs past
// whichever way it turns, and a flick sends it spinning on before it settles back to the tempo.
// A tap writes or erases the note under it: an erased note sinks to a flat chip that never
// lights, and a written one pops back. The dock's Hit flicks the drum.

import { acrossEyeSq, followHand, handInGroup } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const STEPS = 16;
const VOICES = 4;
const COUNT = STEPS * VOICES;
const DRUM = 0.97;
const MOTIF = [0, 2, 3, 2, 0, 4, 3, 1, 0, 2, 3, 4, 2, 3, 1, 0] as const;
// An erased note's chip, as a share of the note's width and height.
const CHIP_WIDE = 0.45;
const CHIP_TALL = 0.18;
// A note's pop in and out: a spring that overshoots a little.
const FILL_SPRING = 170;
const FILL_DAMPING = 13;
const FLASH_FADE = 4;
// A flick's spin (turns a second) fades at this rate (1/s), and is held to this; the dock's Hit
// adds this much.
const COAST = 1.4;
const MAX_SPIN = 3;
const HIT_SPIN = 1.2;
// A tap reaches the note this near it (local units), preferring the drum's near side.
const REACH = 0.4;
const BEHIND = 0.25;
// The drum turning slower than this (turns a second) keeps the way it lit notes last.
const HEADING_MIN = 0.02;
const REST = 1e-3;
const TAU = Math.PI * 2;

const roll: FormBuilder = ({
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
  addons,
}) => {
  const {
    Fn,
    float,
    vec3,
    mix,
    clamp,
    smoothstep,
    floor,
    fract,
    sin,
    cos,
    hash,
    rotate,
    uniform,
    instanceIndex,
    instancedBufferAttribute,
    instancedDynamicBufferAttribute,
    positionLocal,
    TWO_PI,
  } = TSL;
  const { deform, printIn, filmThickness, glassMaterial, wireMaterial } =
    helpers;

  // Where the drum has turned to (turns: the bar clock and the hand's share), and which way the
  // playhead last swept, so notes light as they pass it either way.
  const turn = uniform(0);
  const heading = uniform(1);
  // Each note's place before the drum turns, and how written it is (1 written, 0 erased, past
  // either as it pops) with its flash.
  const centres = new Float32Array(COUNT * 3);
  const noteData = new Float32Array(COUNT * 2);
  const noteAttribute = new THREE.InstancedBufferAttribute(noteData, 2);
  noteAttribute.setUsage(THREE.DynamicDrawUsage);
  const note = instancedDynamicBufferAttribute<"vec2">(noteAttribute, "vec2");
  const centre = instancedBufferAttribute<"vec3">(
    new THREE.InstancedBufferAttribute(centres, 3),
    "vec3"
  );
  const fill = clamp(note.x, -0.2, 1.3);

  const beat = floor(instanceIndex.toFloat().div(VOICES));
  const offset = beat.div(STEPS);
  const phase = fract(turn.sub(offset).mul(heading));
  const lit = float(1)
    .sub(smoothstep(0, mix(float(0.06), float(0.32), U.slice), phase))
    .mul(clamp(fill, 0, 1));
  const position = Fn(() => {
    const angle = offset.mul(TWO_PI);
    const radial = vec3(cos(angle), 0, sin(angle));
    const spread = U.open
      .mul(0.28)
      .add(lit.mul(0.18))
      .add(U.hit.mul(0.07))
      .add(note.y.mul(0.08));
    const flutter = hash(instanceIndex.toFloat())
      .sub(0.5)
      .mul(U.chaos)
      .mul(0.38);
    const wide = mix(float(CHIP_WIDE), float(1), fill);
    const sized = centre.add(
      positionLocal
        .sub(centre)
        .mul(vec3(wide, mix(float(CHIP_TALL), float(1), fill), wide))
    );
    const p = sized.add(radial.mul(spread.add(flutter)));
    return deform(rotate(p, vec3(0, turn.mul(TWO_PI), 0)));
  })();
  const mat = glassMaterial({ roughness: 0.15 });
  mat.positionNode = position;
  mat.iridescenceThicknessNode = filmThickness(220, 820);
  const seam = printIn(mat, solid);
  mat.emissiveNode = accent
    .mul(lit.mul(0.72).add(seam.mul(1.6)).add(U.hit.mul(0.15)))
    .add(mix(accent, vec3(1), 0.5).mul(note.y.mul(1.2)));
  const mesh = new THREE.InstancedMesh(
    new addons.RoundedBoxGeometry(1, 1, 1, 2, 0.17),
    mat,
    COUNT
  );
  const wire = new THREE.InstancedMesh(
    new THREE.BoxGeometry(1, 1, 1),
    wireMaterial(accent, wireOpacity),
    COUNT
  );
  wire.material.positionNode = position;
  const matrix = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const axis = new THREE.Vector3(0, 1, 0);
  const v = new THREE.Vector3();
  const size = new THREE.Vector3();
  const angles: number[] = [];
  for (let step = 0; step < STEPS; step += 1) {
    const angle = (step * TAU) / STEPS;
    q.setFromAxisAngle(axis, -angle);
    for (let part = 0; part < VOICES; part += 1) {
      const pitch = MOTIF[(step + part * 3) % STEPS] ?? 0;
      const height = (part - 1.5) * 0.48 + (pitch - 2) * 0.073;
      v.set(Math.cos(angle) * DRUM, height, Math.sin(angle) * DRUM);
      size.set(0.25, 0.132, (step + part) % 3 === 0 ? 0.17 : 0.31);
      matrix.compose(v, q, size);
      const n = step * VOICES + part;
      mesh.setMatrixAt(n, matrix);
      v.toArray(centres, n * 3);
      angles.push(angle);
    }
  }
  wire.instanceMatrix = mesh.instanceMatrix;
  group.add(mesh, wire);
  group.rotation.x = 0.36;
  group.rotation.z = -0.24;

  const written = Array.from({ length: COUNT }, () => true);
  const fillAt = new Float32Array(COUNT).fill(1);
  const fillSpeed = new Float32Array(COUNT);
  const flash = new Float32Array(COUNT);
  for (let n = 0; n < COUNT; n += 1) {
    noteData[n * 2] = 1;
  }

  const follower = followHand(hand, stage, id);
  const toGroup = new THREE.Quaternion();
  const point = new THREE.Vector3();
  const flick = new THREE.Vector3();
  const eye = new THREE.Vector3();
  const at = new THREE.Vector3();
  // The hand's share of the drum's turn, and the spin a flick left it.
  let crank = 0;
  let spin = 0;
  let grabTurn = 0;
  let grabX = 0;
  let popping = false;

  // A tap writes or erases the note nearest it.
  const tap = (): void => {
    let best = -1;
    let bestGap = REACH * REACH;
    for (let n = 0; n < COUNT; n += 1) {
      const angle = (angles[n] ?? 0) - turn.value * TAU;
      at.set(
        Math.cos(angle) * DRUM,
        centres[n * 3 + 1] ?? 0,
        Math.sin(angle) * DRUM
      );
      const gap = acrossEyeSq(at, point, eye) + (at.dot(eye) < 0 ? BEHIND : 0);
      if (gap < bestGap) {
        bestGap = gap;
        best = n;
      }
    }
    if (best >= 0) {
      const now = !written[best];
      written[best] = now;
      flash[best] = 1;
      fillSpeed[best] = (fillSpeed[best] ?? 0) + (now ? 4 : -3);
      popping = true;
      follower.flash(0.2);
    }
  };

  // Each note springs toward written or erased; true while any still moves.
  const pop = (dt: number): boolean => {
    let moving = false;
    for (let n = 0; n < COUNT; n += 1) {
      const goal = written[n] ? 1 : 0;
      const x = fillAt[n] ?? goal;
      let vel = fillSpeed[n] ?? 0;
      vel += (FILL_SPRING * (goal - x) - FILL_DAMPING * vel) * dt;
      let next = x + vel * dt;
      if (Math.abs(next - goal) < REST && Math.abs(vel) < REST) {
        next = goal;
        vel = 0;
      } else {
        moving = true;
      }
      fillAt[n] = next;
      fillSpeed[n] = vel;
      const glowing = (flash[n] ?? 0) * Math.exp(-FLASH_FADE * dt);
      flash[n] = glowing < REST ? 0 : glowing;
      moving ||= glowing > 0;
      noteData[n * 2] = next;
      noteData[n * 2 + 1] = flash[n] ?? 0;
    }
    noteAttribute.needsUpdate = true;
    return moving;
  };

  return {
    busy: () => follower.holding() || spin !== 0 || popping,
    update: (dt, moving) => {
      const now = follower.step();
      if (now.held || now.released || now.tapped) {
        handInGroup(hand, group, toGroup, point, flick, eye);
      }
      const bpm = stage.bpm > 0 ? stage.bpm : 120;
      const clock = moving ? bpm / 240 : 0;
      // How fast the drum turns, in turns a second.
      let rate = clock + spin;
      if (now.pressed) {
        grabTurn = U.bars.value + crank;
        grabX = point.x;
        spin = 0;
      }
      if (now.held) {
        // The drum's near face follows the hand across it.
        crank = grabTurn + (point.x - grabX) / (TAU * DRUM) - U.bars.value;
        rate = flick.x / (TAU * DRUM);
      } else {
        if (now.released) {
          spin = flick.x / (TAU * DRUM) - clock;
        }
        if (now.hit) {
          spin += HIT_SPIN;
        }
        spin = Math.max(-MAX_SPIN, Math.min(MAX_SPIN, spin));
        crank += spin * dt;
        spin *= Math.exp(-COAST * dt);
        if (Math.abs(spin) < REST) {
          spin = 0;
        }
        rate = clock + spin;
      }
      if (Math.abs(rate) > HEADING_MIN) {
        heading.value = Math.sign(rate);
      }
      turn.value = U.bars.value + crank;
      if (now.tapped) {
        tap();
      }
      if (popping) {
        popping = pop(dt);
      }
    },
  };
};

export default roll;
