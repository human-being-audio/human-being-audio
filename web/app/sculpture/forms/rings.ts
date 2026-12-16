// Pole Field: three interlocking Euclidean rings. Each ring's steps are the onsets of its rhythm,
// lit by a soft light that travels it; Slice sets how many steps sound, Open tilts the rings apart.
// The blueprint draws each ring as its n-gon; the solid is the smooth hoop.
//
// A hand drags a playing point through the field, as the plug-in's morph cube is played: each ring
// turns on its own spring, the innermost lightest, to face a spot just in front of the glass under
// the hand, so far out they gather into one target aimed past the viewer, and the hoops and steps
// nearest the point swell and glow. Letting go mid-flick spins the rings in
// their planes, coasting back to their orbit; a hand held still brakes them. A tap pings a
// resonance around each ring from the point nearest it.

import type { Group, Node, UniformNode, Vector3 } from "three/webgpu";

import type { FormBuilder } from "./index.ts";

interface RingDef {
  readonly n: number;
  readonly k: number;
  readonly r: number;
  readonly tilt: readonly [number, number, number];
  // How far it turns toward the point (0–1), its spring, and how much a flick spins it.
  readonly lean: number;
  readonly stiff: number;
  readonly damp: number;
  readonly spin: number;
}

interface RingMotion {
  readonly def: RingDef;
  readonly g: Group;
  readonly pingFrom: UniformNode<"float">;
  // The turn toward the point as a rotation vector (axis × angle, the group's frame) and its rate.
  readonly steer: Vector3;
  readonly steerV: Vector3;
  roll: number;
  rollV: number;
}

// The playing point stays inside the outer ring; it turns the rings fully this far out. They face
// a spot this far in front of it, toward the viewer, so a ring turned to it stays open to the eye
// rather than turning edge-on.
const PROBE_REACH = 1.25;
const PROBE_FULL = 1.1;
const AIM_DEPTH = 1.4;
// How tightly the glow and swell gather round the point (1/world units²).
const NEAR = 5;
// A ping runs round a ring at this many radians a second, its front this wide (radians), and dies
// away at this rate (1/s).
const PING_SPEED = 4.5;
const PING_WIDTH = 0.38;
const PING_FADE = 1.5;
const PING_LIFE = 2.5;
const MAX_ROLL = 12;
// The dock's Hit (stage.hit = 1) pings it from the top; a change of form (0.36) doesn't.
const HIT_PING = 0.5;
// Friction on a spinning ring (1/s): coasting, braked by a hand held on the field, and frozen.
const COAST = 0.5;
const BRAKE = 2.5;
const STOP = 4;
const REST = 1e-3;

const rings: FormBuilder = ({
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
    vec4,
    mix,
    step,
    floor,
    fract,
    abs,
    clamp,
    exp,
    mod,
    dot,
    atan,
    uniform,
    instanceIndex,
    positionLocal,
    positionWorld,
    normalLocal,
    modelWorldMatrix,
    TWO_PI,
  } = TSL;
  const { deform, printIn, glassMaterial, wireMaterial } = helpers;

  // Where the playing point is (world units) and how present it is, and the last ping's age (s).
  const probe = uniform(new THREE.Vector3());
  const probeOn = uniform(0);
  const pingAge = uniform(PING_LIFE);

  const nearProbe = (p: Node<"vec3">): Node<"float"> => {
    const d = p.sub(probe);
    return exp(dot(d, d).mul(-NEAR)).mul(probeOn);
  };
  // A ping's two fronts leaving `from` round the ring in both directions.
  const pingAt = (angle: Node<"float">, from: Node<"float">): Node<"float"> => {
    const gap = abs(fract(angle.sub(from).div(TWO_PI).add(0.5)).sub(0.5)).mul(
      TWO_PI
    );
    const front = gap.sub(pingAge.mul(PING_SPEED)).div(PING_WIDTH);
    return exp(front.mul(front).negate()).mul(exp(pingAge.mul(-PING_FADE)));
  };

  const defs: readonly RingDef[] = [
    {
      damp: 6,
      k: 3,
      lean: 0.95,
      n: 8,
      r: 0.64,
      spin: 1.3,
      stiff: 70,
      tilt: [0.95, 0.1, 0.2],
    },
    {
      damp: 5,
      k: 5,
      lean: 0.82,
      n: 12,
      r: 1,
      spin: 1,
      stiff: 42,
      tilt: [-0.45, 0.65, 0],
    },
    {
      damp: 4,
      k: 7,
      lean: 0.68,
      n: 16,
      r: 1.36,
      spin: 0.8,
      stiff: 26,
      tilt: [0.25, -0.3, 0.85],
    },
  ];
  const motions = defs.map((def, ri): RingMotion => {
    const { n, k, r } = def;
    const pingFrom = uniform(0);
    const g = new THREE.Group();
    const hoopMat = glassMaterial({
      color: 0xde_dc_f0,
      metalness: 0.85,
      roughness: 0.18,
    });
    hoopMat.positionNode = deform(positionLocal);
    hoopMat.emissiveNode = accent.mul(
      printIn(hoopMat, solid)
        .mul(1.6)
        .add(nearProbe(positionWorld).mul(1.1))
        .add(pingAt(atan(positionLocal.y, positionLocal.x), pingFrom).mul(3))
    );
    const hoop = new THREE.Mesh(
      new THREE.TorusGeometry(r, 0.03, 12, 256),
      hoopMat
    );
    const wire = new THREE.Mesh(
      new THREE.TorusGeometry(r, 0.03, 3, n),
      wireMaterial(accent, wireOpacity)
    );
    wire.material.positionNode = deform(positionLocal);

    const s = instanceIndex.toFloat();
    const kEff = clamp(
      floor(mix(float(k * 0.5), float(Math.min(n, k * 1.7)), U.slice)),
      1,
      n
    );
    const onset = step(mod(s.mul(kEff), float(n)), kEff.sub(0.5));
    const head = fract(U.bars.mul(ri % 2 === 1 ? -0.5 : 0.5).add(ri * 0.13));
    const dist = abs(fract(s.div(n).sub(head).add(0.5)).sub(0.5)).mul(n);
    const glow = exp(dist.mul(dist).mul(-0.7)).mul(onset);
    const ping = pingAt(s.div(n).mul(TWO_PI), pingFrom);
    // The step's own place in the world, for its swell toward the point.
    const stepWorld = modelWorldMatrix.mul(vec4(positionLocal, 1)).xyz;
    const nodeMat = glassMaterial({
      color: 0xff_ff_ff,
      flatShading: true,
      roughness: 0.1,
    });
    nodeMat.positionNode = deform(
      positionLocal.add(
        normalLocal.mul(
          onset
            .mul(mix(float(0.015), float(0.045), U.open))
            .add(glow.mul(0.03))
            .add(nearProbe(stepWorld).mul(0.05))
            .add(ping.mul(0.05))
        )
      )
    );
    const seam = printIn(nodeMat, solid);
    nodeMat.emissiveNode = accent.mul(
      glow
        .mul(0.8)
        .add(onset.mul(0.12))
        .add(U.hit.mul(0.5))
        .add(seam.mul(1.6))
        .add(nearProbe(positionWorld).mul(1.4))
        .add(ping.mul(2.2))
    );
    const nodes = new THREE.InstancedMesh(
      new THREE.IcosahedronGeometry(1, 1),
      nodeMat,
      n
    );
    const m = new THREE.Matrix4();
    for (let j = 0; j < n; j += 1) {
      const ang = (j / n) * Math.PI * 2;
      m.makeScale(0.06, 0.06, 0.06).setPosition(
        Math.cos(ang) * r,
        Math.sin(ang) * r,
        0
      );
      nodes.setMatrixAt(j, m);
    }
    g.add(hoop, wire, nodes);
    group.add(g);
    return {
      def,
      g,
      pingFrom,
      roll: 0,
      rollV: 0,
      steer: new THREE.Vector3(),
      steerV: new THREE.Vector3(),
    };
  });
  const coreMat = glassMaterial({ roughness: 0.08 });
  coreMat.emissiveNode = accent.mul(
    U.swell
      .mul(0.2)
      .add(U.hit.mul(0.8))
      .add(probeOn.mul(0.35))
      .add(printIn(coreMat, solid).mul(1.6))
  );
  const core = new THREE.Mesh(new THREE.IcosahedronGeometry(0.24, 6), coreMat);
  const probeMat = glassMaterial({ roughness: 0.05 });
  probeMat.emissiveNode = accent.mul(1.3).add(vec3(0.35)).mul(probeOn);
  const probeMesh = new THREE.Mesh(
    new THREE.IcosahedronGeometry(1, 3),
    probeMat
  );
  probeMesh.scale.setScalar(0);
  probeMesh.visible = false;
  group.add(core, probeMesh);

  const point = new THREE.Vector3();
  const flick = new THREE.Vector3();
  const aim = new THREE.Vector3();
  const torque = new THREE.Vector3();
  const toGroup = new THREE.Quaternion();
  const base = new THREE.Quaternion();
  const turn = new THREE.Quaternion();
  const euler = new THREE.Euler();
  const normal = new THREE.Vector3();
  const facing = new THREE.Vector3();
  const goal = new THREE.Vector3();
  const local = new THREE.Vector3();
  const zAxis = new THREE.Vector3(0, 0, 1);
  let seenPresses = hand.presses;
  let seenReleases = hand.releases;
  let seenTaps = hand.taps;
  let lastHit = stage.hit;
  let mine = false;
  let reach = 0;
  let spin = 0;

  // The hand's point and velocity in the group's frame, the point kept inside the outer ring.
  const readPoint = (): void => {
    toGroup.copy(group.quaternion).invert();
    const scale = group.scale.x || 1;
    point
      .copy(hand.point)
      .sub(group.position)
      .applyQuaternion(toGroup)
      .divideScalar(scale);
    reach = point.length();
    if (reach > PROBE_REACH) {
      point.multiplyScalar(PROBE_REACH / reach);
      reach = PROBE_REACH;
    }
    flick.copy(hand.velocity).applyQuaternion(toGroup).divideScalar(scale);
    aim
      .copy(hand.eye)
      .applyQuaternion(toGroup)
      .multiplyScalar(AIM_DEPTH)
      .add(point)
      .normalize();
  };

  // Let go: the flick's turn about the centre, as an angular velocity, spins each ring about its
  // own axis and wobbles it.
  const release = (): void => {
    torque
      .crossVectors(point, flick)
      .divideScalar(Math.max(0.3, reach * reach));
    for (const ring of motions) {
      normal.copy(zAxis).applyQuaternion(ring.g.quaternion);
      ring.rollV = THREE.MathUtils.clamp(
        ring.rollV + torque.dot(normal) * ring.def.spin,
        -MAX_ROLL,
        MAX_ROLL
      );
      ring.steerV.addScaledVector(torque, 0.15);
    }
  };

  // A tap: a ping from the point on each ring nearest the hand, a nudge round, and a flash.
  const tap = (): void => {
    pingAge.value = 0;
    for (const [i, ring] of motions.entries()) {
      local.copy(point).applyQuaternion(turn.copy(ring.g.quaternion).invert());
      ring.pingFrom.value = Math.atan2(local.y, local.x);
      ring.rollV += i % 2 === 1 ? -0.9 : 0.9;
    }
    stage.hit = Math.max(stage.hit, 0.45);
  };

  const stepGesture = (): boolean => {
    if (hand.presses !== seenPresses) {
      seenPresses = hand.presses;
      mine = hand.form === id;
    }
    const held = mine && hand.down;
    if (held || hand.releases !== seenReleases) {
      readPoint();
    }
    if (hand.releases !== seenReleases) {
      seenReleases = hand.releases;
      if (mine) {
        release();
      }
    }
    if (hand.taps !== seenTaps) {
      seenTaps = hand.taps;
      if (mine) {
        tap();
      }
    }
    if (stage.hit > lastHit + HIT_PING && !held) {
      point.set(0, 1, 0);
      tap();
    }
    lastHit = stage.hit;
    return held;
  };

  // Each ring's turn toward the point springs from where it is, so the rings lag and swing apart.
  const steerRing = (
    ring: RingMotion,
    held: boolean,
    dt: number,
    friction: number
  ): void => {
    const { def, g, steer, steerV } = ring;
    goal.set(0, 0, 0);
    if (held && reach > 0.05) {
      normal.copy(zAxis).applyQuaternion(base);
      facing.copy(aim);
      // A ring has two faces: it turns the nearer one to the point.
      if (normal.dot(facing) < 0) {
        facing.negate();
      }
      const amount =
        THREE.MathUtils.smoothstep(reach, 0.08, PROBE_FULL) * def.lean;
      facing.lerp(normal, 1 - amount).normalize();
      goal.crossVectors(normal, facing);
      const sine = goal.length();
      if (sine > 1e-6) {
        goal.multiplyScalar(Math.atan2(sine, normal.dot(facing)) / sine);
      }
    }
    steerV.addScaledVector(
      goal
        .sub(steer)
        .multiplyScalar(def.stiff)
        .addScaledVector(steerV, -def.damp),
      dt
    );
    steer.addScaledVector(steerV, dt);
    ring.rollV *= Math.exp(-friction * dt);
    ring.roll += ring.rollV * dt;
    const angle = steer.length();
    if (angle > 1e-6) {
      turn.setFromAxisAngle(local.copy(steer).divideScalar(angle), angle);
    } else {
      turn.identity();
    }
    g.quaternion.multiplyQuaternions(turn, base);
  };

  return {
    busy: () =>
      (mine && hand.down) ||
      probeOn.value > REST ||
      pingAge.value < PING_LIFE ||
      motions.some(
        ({ rollV, steer, steerV }) =>
          Math.abs(rollV) > REST * 10 ||
          steer.lengthSq() > REST * REST ||
          steerV.lengthSq() > REST * REST
      ),
    update: (dt, moving) => {
      if (moving) {
        spin += dt;
      }
      const held = stepGesture();
      let friction = moving ? COAST : STOP;
      if (held) {
        friction = BRAKE;
      }
      const open = 0.6 + stage.macros.open * 0.8;
      for (const [i, ring] of motions.entries()) {
        const { tilt } = ring.def;
        euler.set(
          tilt[0] * open,
          tilt[1] * open + spin * 0.03 * (i + 1),
          tilt[2] +
            spin * (0.12 + i * 0.05) * (i % 2 === 1 ? -1 : 1) +
            ring.roll
        );
        base.setFromEuler(euler);
        steerRing(ring, held, dt, friction);
      }

      probeOn.value +=
        ((held ? 1 : 0) - probeOn.value) *
        (1 - Math.exp(-(held ? 12 : 5) * dt));
      if (probeOn.value < REST) {
        probeOn.value = 0;
      }
      probeMesh.visible = probeOn.value > 0;
      probeMesh.position.copy(point);
      probeMesh.scale.setScalar(0.1 * probeOn.value * solid.value);
      core.position.copy(point).multiplyScalar(0.12 * probeOn.value);
      probe.value
        .copy(point)
        .multiplyScalar(group.scale.x)
        .applyQuaternion(group.quaternion)
        .add(group.position);
      pingAge.value = Math.min(PING_LIFE, pingAge.value + dt);
    },
  };
};

export default rings;
