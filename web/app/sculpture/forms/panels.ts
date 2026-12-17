// Pairwise: two glass panels on one hinge, each carrying its own filter's resonance as a ridge that
// sweeps across it on the bar. Formant moves the ridges, Open raises them, Slice adds fine teeth.
// Each panel is its filter's pad, as the plug-in's two handles are: a hand on a panel takes its
// ridge, across moving the cutoff and up raising the resonance, the ridge growing taller and
// sharper. Let go and the filter rings, ripples running out from its ridge as it glides back to the
// bar's sweep; a tap pings it.

import type { Node } from "three/webgpu";

import { acrossEyeSq, followHand, handInGroup } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

// How far a held ridge goes across its panel, from the panel's middle.
const PAD_X = 0.43;
// How quickly a ridge comes to the hand, follows it, and glides back to the bar's sweep after.
const GRAB_RISE = 12;
const PAD_FOLLOW = 25;
const GRAB_FALL = 2.5;
// A ping: how fast the ridge rings (Hz), how long it takes to fade, and when it is over.
const RING_HZ = 3.2;
const RING_TAU = 0.8;
const PING_END = 4;
// A panel's age since its last ping while it is not ringing: long past its end.
const NO_PING = 99;
// The hand meets a panel on the line along the eye unless the panel is this close to edge-on.
const MIN_FACING = 0.15;
const REST = 1e-3;

const panels: FormBuilder = ({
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
    exp,
    uniformArray,
    instanceIndex,
    positionGeometry,
    TWO_PI,
  } = TSL;
  const { displace, printIn, filmThickness, glassMaterial, wireMaterial } =
    helpers;
  const gold = vec3(0.86, 0.8, 0.22);
  const violet = vec3(0.62, 0.56, 0.98);
  // Each panel's pad: where the hand put its ridge (across the panel), how high (0 low resonance,
  // 1 high), how much the hand has it, and seconds since it was pinged.
  const padX = [0, 0];
  const padQ = [0.5, 0.5];
  const grab = [0, 0];
  const pingAge = [NO_PING, NO_PING];
  const of = (values: number[]) =>
    uniformArray<"float">(values, "float").element(instanceIndex.toUint());
  const padXOf = of(padX);
  const padQOf = of(padQ);
  const grabOf = of(grab);
  const ageOf = of(pingAge);
  const idx = instanceIndex.toFloat();
  const side = idx.mul(2).sub(1);
  // A panel's filter at x across it: how far x is from the cutoff, the resonance's ridge there, how
  // tall the hand makes it, and how it rings after a ping.
  const filterAt = (x: Node<"float">) => {
    // Each panel's cutoff, swept on the bar in opposite directions; the ridge is its resonance.
    const sweep = sin(U.bars.mul(TWO_PI.div(4)).add(idx.mul(1.9))).mul(
      mix(float(0.1), float(0.3), U.slice)
    );
    const swept = mix(float(-0.22), float(0.22), U.formant)
      .mul(side)
      .add(sweep);
    const away = abs(x.sub(mix(swept, padXOf, grabOf)));
    const width = mix(
      float(0.2),
      mix(float(0.28), float(0.12), padQOf),
      grabOf
    );
    const fade = exp(ageOf.div(-RING_TAU));
    return {
      away,
      fade,
      height: mix(float(1), padQOf.mul(1.5).add(0.5), grabOf),
      ridge: float(1).sub(smoothstep(float(0), width, away)),
      ringing: sin(ageOf.mul(TWO_PI.mul(RING_HZ))).mul(fade),
    };
  };
  // g is a point in its leaf's own coordinates.
  const reliefAt = Fn(([g]: [Node<"vec3">]) => {
    const { away, fade, height, ridge, ringing } = filterAt(g.x);
    const ripple = sin(away.mul(30).sub(ageOf.mul(16)))
      .mul(fade)
      .mul(exp(away.mul(-2.5)))
      .mul(0.035);
    const teeth = sin(
      g.x.mul(mix(float(18), float(46), U.slice)).sub(U.time.mul(1.3))
    )
      .mul(0.012)
      .mul(U.slice.add(0.15));
    const drift = cos(g.y.mul(2.6).add(U.time.mul(0.6)).add(idx.mul(2.1)))
      .mul(U.chaos)
      .mul(0.07);
    return ridge
      .mul(mix(float(0.06), float(0.24), U.open))
      .mul(height.mul(ringing.mul(0.8).add(1)))
      .mul(float(1).add(U.hit.mul(0.8)))
      .add(ripple)
      .add(teeth)
      .add(drift);
  });
  // The inverse of each leaf's matrix (set below): it turns about the hinge by -side * 0.34.
  const turn = side.mul(-0.34);
  const toLeaf = (p: Node<"vec3">): Node<"vec3"> => {
    const c = cos(turn);
    const sn = sin(turn);
    const x = p.x.sub(side.mul(c.mul(0.49).add(0.03)));
    const z = p.z.add(side.mul(sn.mul(0.49)));
    return vec3(c.mul(x).sub(sn.mul(z)), p.y, sn.mul(x).add(c.mul(z)));
  };
  const relief = reliefAt(positionGeometry);
  const { position, shaded } = displace((p) => vec3(0, 0, reliefAt(toLeaf(p))));
  const mat = glassMaterial({
    color: 0xe9_e6_da,
    roughness: 0.14,
  });
  mat.positionNode = shaded;
  mat.iridescenceThicknessNode = filmThickness(260, 900);
  const seam = printIn(mat, solid);
  const tint = mix(gold, violet, idx);
  // A held panel dims round its ridge, which lights like a filter's curve on its pad.
  const curve = filterAt(positionGeometry.x);
  mat.emissiveNode = tint
    .mul(abs(relief).mul(3.2).add(0.04))
    .mul(float(1).sub(grabOf.mul(0.55)))
    .add(
      tint.mul(
        curve.ridge.mul(curve.height).mul(grabOf.add(curve.fade.mul(0.6)))
      )
    )
    .add(accent.mul(seam.mul(1.6)))
    .add(tint.mul(U.hit.mul(0.45)));
  const leaves = new THREE.InstancedMesh(
    new THREE.BoxGeometry(0.98, 1.9, 0.07, 64, 48, 1),
    mat,
    2
  );
  const wire = new THREE.InstancedMesh(
    new THREE.BoxGeometry(0.98, 1.9, 0.07, 12, 18, 1),
    wireMaterial(gold, wireOpacity),
    2
  );
  wire.material.positionNode = position;
  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const s = new THREE.Vector3(1, 1, 1);
  const up = new THREE.Vector3(0, 1, 0);
  // Each leaf's middle, the way across it and the way it faces, in the group's frame.
  const leafAt = [new THREE.Vector3(), new THREE.Vector3()];
  const leafAcross = [new THREE.Vector3(), new THREE.Vector3()];
  const leafFacing = [new THREE.Vector3(), new THREE.Vector3()];
  for (let j = 0; j < 2; j += 1) {
    const dir = j * 2 - 1;
    const angle = -dir * 0.34;
    // Each leaf turns about the hinge between them.
    leafAt[j].set(
      dir * (0.03 + 0.49 * Math.cos(angle)),
      0,
      -dir * 0.49 * Math.sin(angle)
    );
    leafAcross[j].set(Math.cos(angle), 0, -Math.sin(angle));
    leafFacing[j].set(Math.sin(angle), 0, Math.cos(angle));
    q.setFromAxisAngle(up, angle);
    m.compose(leafAt[j], q, s);
    leaves.setMatrixAt(j, m);
  }
  wire.instanceMatrix = leaves.instanceMatrix;
  // Their shader moves their ridges, so their bounds would lie.
  leaves.frustumCulled = false;
  wire.frustumCulled = false;

  const hingeMat = new THREE.MeshStandardNodeMaterial({
    color: 0x0b_0c_10,
    metalness: 0.4,
    roughness: 0.25,
  });
  hingeMat.emissiveNode = accent.mul(
    float(0.8).add(U.hit.mul(0.8)).add(printIn(hingeMat, solid))
  );
  const hinge = new THREE.Mesh(
    new THREE.CylinderGeometry(0.03, 0.03, 2, 24, 1),
    hingeMat
  );
  group.add(leaves, wire, hinge);
  group.rotation.x = 0.12;

  const follower = followHand(hand, stage, id);
  const toGroup = new THREE.Quaternion();
  const point = new THREE.Vector3();
  const flick = new THREE.Vector3();
  const eye = new THREE.Vector3();
  const onLeaf = new THREE.Vector3();
  // The panel the hand pressed.
  let held = 0;

  // Where the hand meets the held panel, along the eye's line onto its face: across it and up it.
  const meetHeld = (dt: number): void => {
    const facing = leafFacing[held];
    const toward = eye.dot(facing);
    const along =
      Math.abs(toward) > MIN_FACING
        ? onLeaf.copy(leafAt[held]).sub(point).dot(facing) / toward
        : 0;
    onLeaf.copy(point).addScaledVector(eye, along).sub(leafAt[held]);
    const goalX = Math.max(
      -PAD_X,
      Math.min(PAD_X, onLeaf.dot(leafAcross[held]))
    );
    const goalQ = Math.max(0, Math.min(1, onLeaf.y / 1.9 + 0.5));
    // A new press puts the ridge under the hand at once.
    const follow = grab[held] > REST ? 1 - Math.exp(-PAD_FOLLOW * dt) : 1;
    padX[held] += (goalX - padX[held]) * follow;
    padQ[held] += (goalQ - padQ[held]) * follow;
  };

  const play = (dt: number): void => {
    const now = follower.step();
    if (now.held || now.pressed) {
      handInGroup(hand, group, toGroup, point, flick, eye);
    }
    if (now.pressed) {
      held =
        acrossEyeSq(leafAt[0], point, eye) <= acrossEyeSq(leafAt[1], point, eye)
          ? 0
          : 1;
    }
    for (let j = 0; j < 2; j += 1) {
      if (now.held && j === held) {
        meetHeld(dt);
        grab[j] += (1 - grab[j]) * (1 - Math.exp(-GRAB_RISE * dt));
      } else if (grab[j] > 0) {
        grab[j] *= Math.exp(-GRAB_FALL * dt);
        if (grab[j] < REST) {
          grab[j] = 0;
        }
      }
      if (pingAge[j] < PING_END) {
        pingAge[j] += dt;
      } else {
        pingAge[j] = NO_PING;
      }
    }
    if (now.released) {
      pingAge[held] = 0;
    }
    if (now.hit) {
      pingAge[0] = 0;
      pingAge[1] = 0;
    }
  };

  return {
    busy: () =>
      follower.holding() ||
      grab.some((g) => g > 0) ||
      pingAge.some((age) => age < PING_END),
    update: (dt, moving) => {
      if (moving) {
        group.rotation.y += dt * 0.11;
      }
      play(dt);
    },
  };
};

export default panels;
