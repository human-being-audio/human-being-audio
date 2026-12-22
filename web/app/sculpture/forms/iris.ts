// Lumenverb: eight glass iris blades encircling an acoustic core, opening on the bar as the
// Dark Velvet Noise suction swells and closing like a raised-cosine Choke door. A hand claps into
// the room: a press sends a wavefront across the blades from where it lands, two early reflections
// close behind it, and then the tail sets in as sparse flecks of light, the velvet noise's
// impulses, thinning as the room's energy decays while it holds the blades open. A press held past
// the clap freezes the tail, which stops decaying and glitters on until the hand lets go. The iris
// turns to face the player as the camera goes round.

import type { Node, UniformNode, Vector3 } from "three/webgpu";

import { followHand, handInGroup } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const BLADE_COUNT = 8;
const ROOM_RADIUS = 0.98;
const BLADE_LENGTH = 1.05;
const BLADE_WIDTH = 0.36;
// The arc a blade is bent along, how far out it sits, how far it turns in and how far it leans.
const BLADE_ARC = 0.56;
const BLADE_AT = 0.52;
const BLADE_TURN = 0.5;
const BLADE_LEAN = 0.13;
// Claps still sounding at once.
const CLAPS = 3;
// A clap's direct sound and its two early reflections, each later and fainter.
const FRONTS = [
  { delay: 0, gain: 1 },
  { delay: 0.12, gain: 0.55 },
  { delay: 0.25, gain: 0.32 },
] as const;
const FRONT_SPEED = 2.4;
const FRONT_WIDTH = 0.1;
const FRONT_FADE = 1.5;
const CLAP_LIFE = 1.6;
// The tail builds as the fronts diffuse, then decays.
const BUILD = 0.14;
const DECAY_TAU = 1.2;
const MAX_ROOM = 1.6;
// Flecks a unit across, how often each draws a fresh impulse, and the share lit in a full room.
const FLECK_CELLS = 34;
const FLECK_RATE = 22;
const FLECK_SHARE = 0.18;
const OPEN_GAIN = 0.1;
// A press held this long freezes the tail.
const FREEZE_FROM = 0.2;
const FREEZE_FULL = 0.42;
const FREEZE_RATE = 14;
const CLAP_POWER = 1;
const HIT_POWER = 1.2;
const TILT = 0.16;
const SPIN_RATE = 0.05;
const REST = 1e-3;

interface Clap {
  readonly at: UniformNode<"vec3">;
  readonly age: UniformNode<"float">;
  readonly power: UniformNode<"float">;
}

const iris: FormBuilder = ({
  THREE,
  TSL,
  U,
  stage,
  hand,
  id,
  group,
  accent,
  helpers,
  solids,
}) => {
  const {
    Fn,
    float,
    vec2,
    vec3,
    vec4,
    mix,
    sin,
    cos,
    abs,
    exp,
    step,
    floor,
    hash,
    uniform,
    instanceIndex,
    positionGeometry,
    positionWorld,
    modelWorldMatrixInverse,
    TWO_PI,
  } = TSL;
  const { deform, displace, glassMaterial, lightPipe } = helpers;

  const cobalt = vec3(0.28, 0.66, 0.96);
  const aqua = vec3(0.22, 0.86, 0.78);
  const white = vec3(0.92, 0.97, 1);
  const ice = vec3(0.7, 0.9, 1);
  const idx = instanceIndex.toFloat();
  const phase = idx.div(BLADE_COUNT).mul(TWO_PI);

  // The room's energy (the tail), how frozen it is, and the clock the flecks draw from.
  const room = uniform(0);
  const frozen = uniform(0);
  const tick = uniform(0);
  const claps: Clap[] = Array.from({ length: CLAPS }, () => ({
    age: uniform(CLAP_LIFE),
    at: uniform(new THREE.Vector3()),
    power: uniform(0),
  }));

  // Where a fragment is in the iris's own frame: the blades and ring sit in it untransformed.
  const local = modelWorldMatrixInverse.mul(vec4(positionWorld, 1)).xyz;
  const frontsAt = (p: Node<"vec3">): Node<"float"> => {
    let sum: Node<"float"> = float(0);
    for (const clap of claps) {
      const d = p.sub(clap.at).length();
      for (const front of FRONTS) {
        const t = clap.age.sub(front.delay);
        const x = d.sub(t.mul(FRONT_SPEED)).div(FRONT_WIDTH);
        sum = sum.add(
          exp(x.mul(x).negate())
            .mul(step(0, t))
            .mul(exp(t.mul(-FRONT_FADE)))
            .mul(clap.power.mul(front.gain))
        );
      }
    }
    return sum;
  };

  const breathe = Fn(([p]: [Node<"vec3">]) => {
    const wave = sin(U.bars.mul(TWO_PI.div(4)).add(phase)).mul(
      mix(float(0.05), float(0.16), U.slice)
    );
    const radial = mix(float(0.04), float(0.24), U.open)
      .add(wave)
      .add(U.hit.mul(0.14))
      .add(room.min(1).mul(OPEN_GAIN));
    const ripple = cos(p.x.mul(10).add(U.time.mul(1.2)).add(phase))
      .mul(U.chaos)
      .mul(0.035);
    return vec3(
      cos(phase).mul(radial),
      sin(phase).mul(radial).add(ripple),
      sin(phase.add(U.formant.mul(TWO_PI))).mul(0.06)
    );
  });

  // The tail's impulses: each cell of a blade draws afresh FLECK_RATE times a second, and lights
  // when its draw falls in the share the room's energy allows.
  const cell = floor(positionGeometry.xy.mul(vec2(FLECK_CELLS))).add(64);
  const draw = hash(
    cell.x
      .add(cell.y.mul(131))
      .add(idx.mul(7919))
      .add(floor(tick.mul(FLECK_RATE)).mul(104_729))
  );
  const fleck = step(float(1).sub(room.min(1).mul(FLECK_SHARE)), draw);

  const shaded = displace((p) => breathe(p));
  const mat = glassMaterial({
    film: [220, 820],
    color: 0xd8_e8_f6,
    metalness: 1,
    roughness: 0.14,
  });
  mat.positionNode = shaded;
  const tint = mix(cobalt, aqua, sin(phase).mul(0.5).add(0.5));
  mat.emissiveNode = tint
    .mul(abs(breathe(TSL.positionLocal).z).mul(0.8).add(0.03))
    .add(tint.mul(U.hit.mul(0.45)))
    .add(aqua.mul(frontsAt(local).mul(4.5)))
    .add(mix(white, ice, frozen).mul(fleck.mul(room.min(1).mul(1.4).add(0.6))))
    .add(ice.mul(frozen.mul(room.min(1)).mul(0.3)));

  // A blade is a crescent: a slab bent along an arc about the iris's middle and tapered to its tips.
  const bladeGeo = solids.slab(BLADE_LENGTH, BLADE_WIDTH, 0.03, {
    radius: 0.013,
    segments: [40, 5, 1],
  });
  const at = bladeGeo.getAttribute("position");
  const facing = bladeGeo.getAttribute("normal");
  for (let i = 0; i < at.count; i += 1) {
    const turn = at.getX(i) / BLADE_ARC;
    const tip = Math.abs(at.getX(i) / BLADE_LENGTH) * 2;
    const reach = BLADE_ARC + at.getY(i) * (1 - 0.72 * tip ** 2.2);
    at.setXY(i, Math.sin(turn) * reach, Math.cos(turn) * reach - BLADE_ARC);
    const x = facing.getX(i);
    const y = facing.getY(i);
    facing.setXY(
      i,
      x * Math.cos(turn) + y * Math.sin(turn),
      y * Math.cos(turn) - x * Math.sin(turn)
    );
  }
  const blades = new THREE.InstancedMesh(bladeGeo, mat, BLADE_COUNT);

  const m = new THREE.Matrix4();
  const q = new THREE.Quaternion();
  const s = new THREE.Vector3(1, 1, 1);
  const v = new THREE.Vector3();
  const zAxis = new THREE.Vector3(0, 0, 1);
  const lean = new THREE.Quaternion().setFromAxisAngle(
    new THREE.Vector3(0, 1, 0),
    BLADE_LEAN
  );
  for (let i = 0; i < BLADE_COUNT; i += 1) {
    const angle = (i / BLADE_COUNT) * Math.PI * 2;
    v.set(Math.cos(angle) * BLADE_AT, Math.sin(angle) * BLADE_AT, 0);
    // Leaning along its length, each blade passes under the next and over the one before.
    q.setFromAxisAngle(zAxis, angle - Math.PI / 2 + BLADE_TURN).multiply(lean);
    m.compose(v, q, s);
    blades.setMatrixAt(i, m);
  }

  // The mount: a machined ring, lit from inside.
  const mountMat = glassMaterial({
    color: 0xc4_ca_d8,
    film: [240, 480],
    iridescence: 0.4,
    metalness: 1,
    roughness: 0.24,
  });
  mountMat.positionNode = deform(TSL.positionLocal);
  const mount = new THREE.Mesh(
    solids
      .turned(
        [
          [1.02, -0.06],
          [1.1, -0.06],
          [1.1, -0.02],
          [1.085, 0],
          [1.1, 0.02],
          [1.1, 0.06],
          [1.02, 0.06],
          [1.02, -0.06],
        ],
        { chamfer: 0.01, turns: 192 }
      )
      .rotateX(Math.PI / 2),
    mountMat
  );
  const ring = new THREE.Mesh(
    new THREE.TorusGeometry(ROOM_RADIUS, 0.03, 16, 192),
    lightPipe(
      accent
        .mul(float(0.6).add(U.hit.mul(0.8)))
        .add(white.mul(frontsAt(local).mul(3)))
        .add(ice.mul(frozen.mul(room.min(1)).mul(1.2)))
    )
  );
  group.add(blades, mount, ring);

  const up = new THREE.Vector3(0, 1, 0);
  const xAxis = new THREE.Vector3(1, 0, 0);
  const yaw = new THREE.Quaternion();
  const tilt = new THREE.Quaternion().setFromAxisAngle(xAxis, TILT);
  const spin = new THREE.Quaternion();
  let azimuth = 0;
  let spun = 0;
  blades.onBeforeRender = (_renderer, _scene, camera) => {
    azimuth = Math.atan2(camera.position.x, camera.position.z);
  };

  const follower = followHand(hand, stage, id);
  const toGroup = new THREE.Quaternion();
  const point = new THREE.Vector3();
  const flick = new THREE.Vector3();
  const eye = new THREE.Vector3();
  let charge = 0;
  let nextClap = 0;

  // Where the hand meets the iris's face (local z = 0), along the eye's line through the hand, kept
  // inside the room.
  const readFace = (out: Vector3): Vector3 => {
    handInGroup(hand, group, toGroup, point, flick, eye);
    const t = Math.abs(eye.z) > 0.12 ? -point.z / eye.z : 0;
    out.set(point.x + t * eye.x, point.y + t * eye.y, 0);
    const r = Math.hypot(out.x, out.y);
    return r > ROOM_RADIUS ? out.multiplyScalar(ROOM_RADIUS / r) : out;
  };

  const clap = (power: number, centre: boolean): void => {
    const sound = claps[nextClap];
    nextClap = (nextClap + 1) % CLAPS;
    if (centre) {
      sound.at.value.set(0, 0, 0);
    } else {
      readFace(sound.at.value);
    }
    sound.age.value = 0;
    sound.power.value = power;
    charge += power;
    follower.flash(0.15 + 0.2 * power);
  };

  const stepRoom = (dt: number): void => {
    const now = follower.step();
    if (now.pressed) {
      clap(CLAP_POWER, false);
    }
    if (now.hit) {
      clap(HIT_POWER, true);
    }
    const goal = now.held
      ? THREE.MathUtils.smoothstep(hand.held, FREEZE_FROM, FREEZE_FULL)
      : 0;
    frozen.value += (goal - frozen.value) * (1 - Math.exp(-FREEZE_RATE * dt));
    const diffused = charge * (1 - Math.exp(-dt / BUILD));
    charge -= diffused;
    room.value = Math.min(
      MAX_ROOM,
      (room.value + diffused) * Math.exp((-dt / DECAY_TAU) * (1 - frozen.value))
    );
    for (const sound of claps) {
      sound.age.value = Math.min(CLAP_LIFE, sound.age.value + dt);
    }
    // Wrapped, so the flecks' draws stay within the hash's range however long the page is open.
    tick.value = (tick.value + dt) % 1000;
  };

  return {
    busy: () =>
      follower.holding() ||
      room.value > REST ||
      charge > REST ||
      frozen.value > REST ||
      claps.some((sound) => sound.age.value < CLAP_LIFE),
    update: (dt, moving) => {
      if (moving) {
        spun += dt * SPIN_RATE;
      }
      yaw.setFromAxisAngle(up, azimuth + Math.sin(U.time.value * 0.23) * 0.18);
      spin.setFromAxisAngle(zAxis, -spun);
      group.quaternion.copy(yaw).multiply(tilt).multiply(spin);
      stepRoom(dt);
    },
  };
};

export default iris;
