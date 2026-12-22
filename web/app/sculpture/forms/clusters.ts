// Kindred: a nine-pad kit under the map it was drawn from. Each soft pad sits in its own well and
// has a colour; the sounds nearest to it float over it, and a hit sends them up like dust off a
// drum. The pads play a quiet pattern of their own. A hand plays the pad under it, harder the
// longer it leans, and sliding while it holds bends the pad's neighbours toward the finger.

import type { Node } from "three/webgpu";

import { followHand, handInGroup } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const PADS = 9;
const PITCH = 0.72;
const PAD = 0.61;
const PER_PAD = 14;
const SINK = 0.075;
const PLATE = 0.16;
// Which pads each sixteenth plays, a bit a pad.
const PATTERN = [
  0b0_0000_0001, 0, 0b0_0010_0000, 0, 0b0_0001_0000, 0, 0b0_0010_0000,
  0b0_1000_0000, 0b0_0000_0001, 0, 0b0_0010_0001, 0, 0b0_0001_0000,
  0b1_0000_0000, 0b0_0010_0000, 0b0_0100_0000,
] as const;
const RISE = 26;
const FALL = 4.6;
const DUST_FALL = 1.7;
const FOLLOW = 12;
const REST = 1e-3;

const clusters: FormBuilder = ({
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
    exp,
    float,
    hash,
    instanceIndex,
    mix,
    positionGeometry,
    positionLocal,
    sin,
    uniform,
    uniformArray,
    vec3,
  } = TSL;
  const { deform, displace, glassMaterial, spectrum } = helpers;
  const pressed = Array.from({ length: PADS }, () => 0);
  const lit = Array.from({ length: PADS }, () => 0);
  const pressedNode = uniformArray<"float">(pressed, "float");
  const litNode = uniformArray<"float">(lit, "float");
  const finger = uniform(new THREE.Vector3());
  const lean = uniform(0);
  const tintOf = (pad: Node<"float">) =>
    mix(spectrum(pad.div(PADS).mul(0.82).add(0.62)), accent, 0.35);

  // The board: a machined plate with a chamfered edge.
  const board = glassMaterial({
    clearcoat: 0.6,
    color: 0x2a_28_38,
    film: [260, 620],
    iridescence: 0.45,
    metalness: 1,
    roughness: 0.34,
  });
  board.positionNode = deform(positionLocal);
  const plate = new THREE.Mesh(
    solids.slab(PITCH * 3 + 0.2, PITCH * 3 + 0.2, PLATE, {
      bevel: 4,
      radius: 0.07,
      segments: [16, 16, 1],
    }),
    board
  );
  plate.position.z = -PLATE / 2;

  const pad = instanceIndex.toFloat();
  const at = vec3(
    pad.mod(3).sub(1).mul(PITCH),
    pad.div(3).floor().sub(1).mul(PITCH).negate(),
    0
  );
  // A pad is a cushion: domed, sinking where it is played, and pulled toward a hand that leans.
  const rubber = glassMaterial({
    clearcoat: 0.7,
    clearcoatRoughness: 0.3,
    film: [300, 700],
    iridescence: 0.4,
    metalness: 0.35,
    roughness: 0.42,
  });
  rubber.positionNode = displace((p) => {
    const edge = p.xy.div(PAD / 2);
    const dome = float(1)
      .sub(edge.x.pow(4))
      .mul(float(1).sub(edge.y.pow(4)));
    const world = p.add(at);
    const off = finger.sub(world);
    const near = exp(off.xy.dot(off.xy).mul(-4)).mul(lean);
    const top = p.z.max(0).mul(10).min(1);
    return at.add(
      vec3(
        off.x.mul(near).mul(0.16),
        off.y.mul(near).mul(0.16),
        dome
          .mul(top)
          .mul(
            float(0.05).sub(
              pressedNode.element(instanceIndex.toUint()).mul(0.05)
            )
          )
          .sub(pressedNode.element(instanceIndex.toUint()).mul(SINK))
          .sub(near.mul(top).mul(0.09))
      )
    );
  });
  const tint = tintOf(pad);
  rubber.colorNode = mix(vec3(0.5), tint, 0.72);
  const centre = positionGeometry.xy.length().div(PAD / 2);
  rubber.emissiveNode = tint.mul(
    exp(centre.mul(centre).mul(-1.6))
      .mul(litNode.element(instanceIndex.toUint()).mul(1.7))
      .add(U.hit.mul(0.3))
      .add(0.05)
  );
  const pads = new THREE.InstancedMesh(
    solids.slab(PAD, PAD, 0.18, {
      bevel: 5,
      radius: 0.085,
      segments: [14, 14, 1],
    }),
    rubber,
    PADS
  );

  // Each pad's light spills on the bezel round it.
  const bezel = new THREE.MeshStandardNodeMaterial({
    color: 0x0a_09_10,
    metalness: 0.8,
    roughness: 0.3,
  });
  bezel.positionNode = deform(positionLocal.add(at));
  bezel.emissiveNode = tint.mul(
    litNode.element(instanceIndex.toUint()).mul(1.3).add(0.09)
  );
  const wells = new THREE.InstancedMesh(
    solids.slab(PAD + 0.055, PAD + 0.055, 0.05, {
      bevel: 3,
      radius: 0.024,
      segments: [6, 6, 1],
    }),
    bezel,
    PADS
  );

  // The map: the sounds nearest each pad, gathered over it.
  const sound = instanceIndex.toFloat();
  const owner = sound.div(PER_PAD).floor();
  const lift = litNode.element(owner.toUint());
  const scatter = vec3(
    hash(sound.add(1)),
    hash(sound.add(701)),
    hash(sound.add(1409))
  );
  const angle = scatter.x
    .mul(Math.PI * 2)
    .add(U.time.mul(scatter.y.sub(0.5)).mul(0.7));
  const out = scatter.y.sqrt().mul(mix(float(0.2), float(0.44), U.open));
  const cloud = vec3(
    owner.mod(3).sub(1).mul(PITCH).add(angle.cos().mul(out)),
    owner.div(3).floor().sub(1).mul(-PITCH).add(angle.sin().mul(out)),
    scatter.z
      .mul(0.42)
      .add(0.28)
      .add(sin(U.time.mul(0.8).add(sound)).mul(0.03))
      .add(lift.mul(scatter.x).mul(0.55))
  );
  const seed = glassMaterial({ film: [240, 760], roughness: 0.1 });
  seed.positionNode = deform(
    positionGeometry.mul(scatter.x.mul(0.02).add(0.017)).add(cloud)
  );
  const own = tintOf(owner);
  seed.colorNode = mix(vec3(0.95), own, 0.55);
  seed.emissiveNode = own.mul(lift.mul(1.5).add(U.hit.mul(0.4)).add(0.16));
  const seeds = new THREE.SphereGeometry(1, 16, 12);
  seeds.boundingSphere = new THREE.Sphere(new THREE.Vector3(), 1.55);
  group.add(
    plate,
    wells,
    pads,
    new THREE.InstancedMesh(seeds, seed, PADS * PER_PAD)
  );
  group.rotation.set(-0.72, 0.34, 0.12);

  const follower = followHand(hand, stage, id);
  const turn = new THREE.Quaternion();
  const point = new THREE.Vector3();
  const flick = new THREE.Vector3();
  const eye = new THREE.Vector3();
  const goal = Array.from({ length: PADS }, () => 0);
  let under = -1;
  let sixteenth = -1;

  const play = (index: number, level: number): void => {
    goal[index] = Math.max(goal[index], level);
    lit[index] = Math.max(lit[index], level);
  };
  // The hand lands on the pads along the way it looks at them.
  const reachPads = (): void => {
    handInGroup(hand, group, turn, point, flick, eye);
    if (Math.abs(eye.z) > 0.05) {
      point.addScaledVector(eye, -point.z / eye.z);
    }
    const column = Math.round(point.x / PITCH) + 1;
    const row = 1 - Math.round(point.y / PITCH);
    const inside = column >= 0 && column < 3 && row >= 0 && row < 3;
    under = inside ? row * 3 + column : -1;
  };
  return {
    busy: () =>
      follower.holding() ||
      lean.value > REST ||
      lit.some((level) => level > REST),
    update: (dt, moving) => {
      const now = follower.step();
      if (now.pressed || now.held || now.tapped) {
        reachPads();
      }
      if (now.pressed) {
        finger.value.copy(point);
      }
      if (now.pressed && under >= 0) {
        play(under, 1.25);
        follower.flash(0.3);
      }
      if (now.hit) {
        for (let index = 0; index < PADS; index += 1) {
          play(index, 1);
        }
      }
      const step = Math.floor(U.bars.value * 16);
      if (moving && step !== sixteenth) {
        const hits = PATTERN[step % PATTERN.length];
        for (let index = 0; index < PADS; index += 1) {
          if (Math.floor(hits / 2 ** index) % 2 === 1) {
            play(index, 0.62);
          }
        }
      }
      sixteenth = step;
      if (now.held) {
        finger.value.lerp(point, 1 - Math.exp(-FOLLOW * dt));
      }
      lean.value +=
        ((now.held ? 1 : 0) - lean.value) * (1 - Math.exp(-FOLLOW * dt));
      for (let index = 0; index < PADS; index += 1) {
        const leaning = now.held && index === under ? 1 : 0;
        goal[index] = Math.max(leaning, goal[index] * Math.exp(-FALL * 2 * dt));
        const rate = goal[index] > pressed[index] ? RISE : FALL;
        pressed[index] +=
          (Math.min(1, goal[index]) - pressed[index]) *
          (1 - Math.exp(-rate * dt));
        lit[index] = Math.max(
          leaning * 0.8,
          lit[index] * Math.exp(-DUST_FALL * dt)
        );
      }
    },
  };
};

export default clusters;
