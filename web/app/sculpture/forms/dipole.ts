// Phase Weld: a cross-track acoustic force field drawn as light. Two phase-locked poles sit on the
// central axis while twenty-four Bark field lines part symmetrically into stereo wings around the
// corridor. Open widens the parting halo, Formant shifts the focus waist, Chaos stirs magnetic
// shimmer, and a hit locks the equatorial 0° phase ring in emerald fire. A hand is the competing
// track: the field lines part around it, glowing where they bend, and swing back through where it
// was when it lets go. A tap welds the phase: a pulse leaves both poles along every line and locks
// the 0° ring where they meet.

import type { Node } from "three/webgpu";

import { followHand, handInGroup } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const LINES = 24;
const H = 1.02;
// How far across the eye's line the hand parts the field, and how far it moves a line at the hand.
// Lines keep their order while the most a line moves stays under √(e/2) ≈ 1.17 reaches, the
// parting's overshoot included.
const PART_REACH = 0.42;
const PART = 0.34;
// The parting's spring (Hz) and damping ratio: under 1 it overshoots, so a field let go swings back
// through where the hand was before it settles.
const PART_HZ = 1.6;
const PART_DAMPING = 0.4;
// A weld's pulse: how long it takes from the poles to the ring, and how bright the ring locks.
const WELD_SECONDS = 0.7;
const LOCK_FLASH = 0.8;
// Where the pulse sits while none is in flight, in its own measure (1 at the poles, 0 at the ring):
// too far beyond the poles to light them.
const NO_WELD = 4;
const STEP = 1 / 120;
const REST = 1e-3;

const dipole: FormBuilder = ({
  THREE,
  TSL,
  U,
  stage,
  hand,
  id,
  group,
  helpers,
  solids,
}) => {
  const {
    float,
    vec3,
    mix,
    fract,
    sin,
    cos,
    abs,
    exp,
    pow,
    dot,
    normalize,
    uniform,
    instanceIndex,
    positionLocal,
    positionGeometry,
    PI,
  } = TSL;
  const { deform, glassMaterial, lightPipe, strand, strandAt } = helpers;
  const emerald = vec3(0.14, 0.94, 0.56);
  const gold = vec3(1, 0.78, 0.28);
  // The hand in the field's own frame, and the way to the camera there.
  const handAt = uniform(new THREE.Vector3());
  const handEye = uniform(new THREE.Vector3(0, 0, 1));
  const push = uniform(0);
  const weldFront = uniform(NO_WELD);

  // A field arc at t (0 the south pole, 1 the north), curving from -H to +H and parting around the
  // central corridor as Open rises, breathing with the bar clock; and how far the hand parts it.
  const arcAt = (t: Node<"float">) => {
    const phi = instanceIndex.toFloat().div(LINES).mul(PI.mul(2));
    const y = mix(float(-H), float(H), t);
    const waist = mix(float(-0.35), float(0.35), U.formant);
    const off = y.sub(waist).mul(1.85);
    const focus = exp(off.mul(off).negate());
    const spread = mix(float(0.46), float(1.08), U.open).add(U.hit.mul(0.24));
    const ripple = sin(
      t
        .mul(PI.mul(4))
        .sub(U.bars.mul(PI.mul(2)))
        .add(phi.mul(2))
    )
      .mul(0.055)
      .mul(U.chaos);
    const reachOut = spread.mul(float(0.62).add(focus.mul(0.55)));
    const rArc = sin(PI.mul(t)).mul(reachOut.add(ripple));
    const cPhi = cos(phi);
    const sPhi = sin(phi);
    const centre = vec3(cPhi.mul(rArc), y, sPhi.mul(rArc));
    const away = centre.sub(handAt);
    const across = away.sub(handEye.mul(dot(away, handEye)));
    const parting = exp(dot(across, across).div(-(PART_REACH ** 2))).mul(push);
    return {
      cPhi,
      // The arc's analytic derivative wrt t, for clean Frenet tube cross-sections.
      drdt: cos(PI.mul(t)).mul(PI).mul(reachOut),
      focus,
      parted: centre.add(
        normalize(across.add(vec3(0, 1e-4, 0))).mul(parting.mul(PART))
      ),
      parting,
      sPhi,
    };
  };

  const lineMat = glassMaterial({
    film: [250, 720],
    iridescence: 0.6,
    metalness: 1,
    roughness: 0.18,
  });
  lineMat.positionNode = strand(
    (at) => arcAt(at).parted,
    (at) => arcAt(at).focus.mul(0.45).add(0.85).add(U.hit.mul(0.9)).mul(0.0165),
    // Straight across every arc's own plane but one, which it leaves by a hair.
    [0.017, 0.003, 1]
  );
  const t = strandAt;
  const idx = instanceIndex.toFloat();
  const pulse = pow(
    fract(t.sub(U.time.mul(0.28)).add(idx.mul(0.19))),
    float(9)
  );
  const midBand = sin(PI.mul(t));
  // The weld's pulse, running from both poles to the ring.
  const fromRing = abs(t.sub(0.5)).mul(2).sub(weldFront).mul(9);
  const weld = exp(fromRing.mul(fromRing).negate());
  const tint = mix(emerald, gold, pow(midBand, float(1.8)).mul(0.55));
  lineMat.colorNode = mix(vec3(0.95), tint, 0.6);
  lineMat.emissiveNode = tint
    .mul(float(0.04).add(pulse.mul(1.35)).add(U.hit.mul(0.65)))
    .add(emerald.mul(abs(arcAt(t).parting).mul(0.9)))
    .add(gold.mul(weld.mul(2.4)));
  const lines = new THREE.InstancedMesh(
    solids.strand({ reach: 1.5, segments: 128, sides: 8 }),
    lineMat,
    LINES
  );

  // Twin phase-locked Key & Main cores sitting at the dipole axis, pulsing in 0° lock and firing
  // as a weld leaves them.
  const leaving = weldFront.oneMinus().mul(6);
  const poleMat = glassMaterial({
    film: [240, 740],
    roughness: 0.1,
  });
  poleMat.positionNode = deform(positionLocal);
  poleMat.emissiveNode = mix(emerald, gold, abs(positionGeometry.y).mul(1.6))
    .mul(float(0.14).add(U.hit.mul(0.9)))
    .add(gold.mul(exp(leaving.mul(leaving).negate()).mul(1.5)));
  const poles = [-H * 0.64, H * 0.64].map((y) => {
    const core = new THREE.Mesh(
      new THREE.IcosahedronGeometry(0.17, 12),
      poleMat
    );
    core.position.y = y;
    return core;
  });

  // Equatorial 0° Sub Phase-Lock ring orbiting the corridor waist.
  const ringMat = lightPipe(emerald.mul(float(0.55).add(U.hit.mul(1.1))));
  const ring = new THREE.Mesh(
    new THREE.TorusGeometry(0.74, 0.021, 16, 192),
    ringMat
  );
  ring.rotation.x = Math.PI / 2;

  const field = new THREE.Group();
  field.add(lines, ...poles, ring);
  group.add(field);
  group.rotation.set(0.22, -0.3, 0.08);

  const follower = followHand(hand, stage, id);
  const toGroup = new THREE.Quaternion();
  const toField = new THREE.Quaternion();
  const point = new THREE.Vector3();
  const flick = new THREE.Vector3();
  const eye = new THREE.Vector3();
  const omega = 2 * Math.PI * PART_HZ;
  let pushSpeed = 0;
  // Seconds since a weld left the poles; below 0, none is in flight.
  let weldAge = -1;

  const play = (dt: number): void => {
    const now = follower.step();
    if (now.held) {
      handInGroup(hand, group, toGroup, point, flick, eye);
      toField.copy(field.quaternion).invert();
      handAt.value.copy(point).applyQuaternion(toField);
      handEye.value.copy(eye).applyQuaternion(toField);
    }
    if (now.tapped || now.hit) {
      weldAge = 0;
    }
    const goal = now.held ? 1 : 0;
    for (let left = dt; left > 0; left -= STEP) {
      const h = Math.min(STEP, left);
      pushSpeed +=
        (omega * omega * (goal - push.value) -
          2 * PART_DAMPING * omega * pushSpeed) *
        h;
      push.value += pushSpeed * h;
    }
    if (
      !now.held &&
      Math.abs(push.value) < REST &&
      Math.abs(pushSpeed) < REST
    ) {
      push.value = 0;
      pushSpeed = 0;
    }
    if (weldAge >= 0) {
      weldAge += dt;
      if (weldAge < WELD_SECONDS) {
        weldFront.value = 1 - weldAge / WELD_SECONDS;
      } else {
        weldAge = -1;
        weldFront.value = NO_WELD;
        follower.flash(LOCK_FLASH);
      }
    }
  };

  return {
    busy: () =>
      follower.holding() || push.value !== 0 || pushSpeed !== 0 || weldAge >= 0,
    update: (dt, moving) => {
      if (moving) {
        field.rotation.y += dt * 0.18;
      }
      play(dt);
      const s = 0.76 + 0.42 * U.open.value + 0.18 * U.hit.value;
      ring.scale.set(s, s, 1);
      ring.position.y = (U.formant.value - 0.5) * 0.55;
    },
  };
};

export default dipole;
