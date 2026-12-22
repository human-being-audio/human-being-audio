// Isotidal: one note's overtones as a tide. Every partial leaves the same point and fans out over
// the field, carried by a slow flow, while the fundamental runs straight through the middle and
// never moves. Open fans them wider. A hand is a stone in the stream: the partials part round it
// and drag after it, thickly, the way the plug-in's viscous field does; a tap sends a swell down
// the whole field.

import { followHand, handInGroup } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const PARTIALS = 44;
const X = 1.4;
// How wide the hand parts the partials, and how thickly the field follows it and settles after.
const REACH = 0.42;
const PUSH = 0.4;
const DRAG = 7;
const SETTLE = 1.8;
const SWELL_SECONDS = 1.6;
const REST = 1e-3;

const tide: FormBuilder = ({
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
  const { exp, float, instanceIndex, mix, sin, smoothstep, uniform, vec3 } =
    TSL;
  const { deform, glassMaterial, strand, strandAt } = helpers;
  // Where a partial lies in the fan, −1 to 1.
  const k = instanceIndex.toFloat().add(0.5).div(PARTIALS).mul(2).sub(1);
  const stone = uniform(new THREE.Vector3());
  const push = uniform(0);
  const swellAt = uniform(-1);

  const surge = smoothstep(0, 1, swellAt).mul(swellAt.oneMinus().max(0));
  const crest = (t: typeof strandAt) => {
    const from = t.sub(swellAt.mul(1.3)).div(0.12);
    return exp(from.mul(from).negate()).mul(surge).mul(4);
  };
  const material = glassMaterial({
    film: [280, 760],
    metalness: 1,
    roughness: 0.18,
  });
  material.positionNode = strand(
    (t) => {
      const fan = smoothstep(-0.05, 0.9, t);
      const flow = sin(t.mul(5.2).sub(U.time.mul(0.9)).add(k.mul(2.6)))
        .mul(float(0.07).add(U.chaos.mul(0.12)))
        .add(crest(t).mul(k.sign()).mul(0.16));
      const free = vec3(
        mix(float(-X), float(X), t).sub(k.mul(k).mul(fan).mul(0.32)),
        k
          .mul(mix(float(0.42), float(1.12), U.open))
          .add(flow)
          .mul(fan),
        sin(k.mul(2.7).add(t.mul(2.2)).sub(U.time.mul(0.35)))
          .mul(fan)
          .mul(0.46)
      );
      const away = free.sub(stone);
      const near = exp(away.dot(away).div(-(REACH ** 2)));
      return free.add(
        away
          .add(vec3(0, k.mul(0.05), 0))
          .normalize()
          .mul(near)
          .mul(push.mul(PUSH))
      );
    },
    // Each partial swells and thins as its energy passes, and ends in a drop.
    (t) => {
      const tip = t.oneMinus().div(0.02);
      return sin(k.mul(9).sub(t.mul(6)).add(U.time.mul(1.3)))
        .mul(0.004)
        .add(0.0125)
        .add(exp(tip.mul(tip).negate()).mul(0.014))
        .mul(smoothstep(-0.02, 0.2, t).mul(0.7).add(0.3));
    },
    [0, 0, 1]
  );
  const violet = vec3(0.56, 0.3, 1);
  const rose = vec3(1, 0.42, 0.74);
  const cyan = vec3(0.24, 0.8, 1);
  const tint = k
    .lessThan(0)
    .select(mix(violet, cyan, k.negate()), mix(violet, rose, k));
  material.colorNode = mix(vec3(0.95), tint, 0.6);
  material.emissiveNode = tint.mul(
    crest(strandAt).add(strandAt.pow(6).mul(0.75)).add(U.hit.mul(0.4)).add(0.04)
  );
  const partials = new THREE.InstancedMesh(
    solids.strand({ reach: 1.55, segments: 128, sides: 8 }),
    material,
    PARTIALS
  );

  // The fundamental: it stays centred whatever its overtones do.
  const root = glassMaterial({ film: [300, 640], roughness: 0.12 });
  root.colorNode = mix(vec3(0.95), accent, 0.4);
  root.positionNode = deform(TSL.positionLocal);
  root.emissiveNode = accent.mul(
    U.swell.mul(0.18).add(U.hit.mul(0.6)).add(0.1)
  );
  const fundamental = new THREE.Mesh(
    new THREE.CapsuleGeometry(0.05, X * 2, 8, 24, 32).rotateZ(Math.PI / 2),
    root
  );
  const source = new THREE.Mesh(new THREE.SphereGeometry(0.13, 48, 32), root);
  source.position.x = -X;
  group.add(partials, fundamental, source);
  group.rotation.set(0.24, -0.42, 0.06);

  const follower = followHand(hand, stage, id);
  const turn = new THREE.Quaternion();
  const point = new THREE.Vector3();
  const flick = new THREE.Vector3();
  const eye = new THREE.Vector3();
  return {
    busy: () => follower.holding() || push.value > REST || swellAt.value >= 0,
    update: (dt) => {
      const now = follower.step();
      if (now.held) {
        handInGroup(hand, group, turn, point, flick, eye);
        if (push.value < REST) {
          stone.value.copy(point);
        }
        stone.value.lerp(point, 1 - Math.exp(-DRAG * dt));
      }
      const rate = now.held ? DRAG : SETTLE;
      push.value +=
        ((now.held ? 1 : 0) - push.value) * (1 - Math.exp(-rate * dt));
      if (now.tapped || now.hit) {
        swellAt.value = 0;
      } else if (swellAt.value >= 0) {
        swellAt.value += dt / SWELL_SECONDS;
        if (swellAt.value >= 1) {
          swellAt.value = -1;
        }
      }
    },
  };
};

export default tide;
