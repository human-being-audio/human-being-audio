// Orbit Tension: four orbital glass node rings linked by opposing counter-rotating spiral filaments
// around a glowing central morph core that warps and accelerates with Swirl and Chaos. A hand
// pulls the core: a press grabs it off centre, the filaments stretch after it, their inner ends
// most, and the node rings turn to it, all glowing with the tension. Let go and it returns on a
// spring, the plug-in's Spring return: it springs back through the centre, and a flick on release
// slings it into an orbit that decays to rest.

import type { Vector3 } from "three/webgpu";

import { followHand } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const NODES = 4;
const FIBRES = 8;
const NODE_RADIUS = 0.22;
// How far round the core a filament winds on its way out.
const WIND = 2.3;
// How far the core can be pulled, and how hard the hand holds it.
const PULL_MAX = 0.75;
const HOLD_FOLLOW = 18;
// The return spring: its stiffness (1/s², a 1.2 s swing) and damping (1/s, a swing's height halves
// in about a second).
const SPRING = 26;
const DAMPING = 1.3;
// A release keeps the hand's flick, up to this speed.
const MAX_FLING = 4;
// How much of the pull each node ring follows; a filament's inner end goes with the core.
const RING_FOLLOW = 0.3;
const HIT_FLING = 2.4;
const STEP = 1 / 120;
const REST = 2e-3;

const vortex: FormBuilder = ({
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
    cos,
    cross,
    float,
    instanceIndex,
    mix,
    mx_noise_float,
    rotate,
    sin,
    smoothstep,
    uniform,
    uniformArray,
    vec3,
    TWO_PI,
  } = TSL;
  const { displace, glassMaterial, lightPipe, strand, strandAt } = helpers;

  const violet = vec3(0.68, 0.36, 0.96);
  const cyan = vec3(0.26, 0.84, 0.94);
  const homes = [
    new THREE.Vector3(-0.76, 0.4, 0.3),
    new THREE.Vector3(0.76, -0.4, 0.3),
    new THREE.Vector3(-0.76, -0.4, -0.3),
    new THREE.Vector3(0.76, 0.4, -0.3),
  ];

  // Where the core is pulled to, in the vortex's own frame, and how hard (0 → 1).
  const pull = uniform(new THREE.Vector3());
  const tension = uniform(0);

  // Each node's filaments leave the core together, wind round it, one node's one way and the
  // next's the other, and open into the node's ring.
  const node = instanceIndex.toFloat().div(FIBRES).floor();
  const fibre = instanceIndex.toFloat().mod(FIBRES).div(FIBRES);
  const home = uniformArray<"vec3">(homes, "vec3").element(node.toUint());
  const way = node.mod(2).mul(2).sub(1);
  const axis = home.sub(pull.mul(1 - RING_FOLLOW)).normalize();
  const across = cross(vec3(0, 1, 0), axis).normalize();
  const upward = cross(axis, across);
  const filament = strand(
    (t) => {
      const wind = t
        .oneMinus()
        .pow(1.4)
        .mul(way)
        .mul(mix(float(WIND * 0.6), float(WIND), U.slice).add(U.hit.mul(0.5)));
      const flutter = sin(
        t.mul(9).sub(U.time.mul(1.8)).add(fibre.mul(TWO_PI)).add(node)
      )
        .mul(sin(t.mul(Math.PI)))
        .mul(float(0.02).add(U.chaos.mul(0.07)));
      const spread = mix(float(0.05), float(NODE_RADIUS), t.mul(t)).add(
        sin(t.mul(Math.PI)).mul(mix(float(0.01), float(0.12), U.open))
      );
      const round = fibre
        .mul(TWO_PI)
        .add(t.mul(way).mul(2.6))
        .add(U.bars.mul(TWO_PI.div(4)).mul(way));
      const path = rotate(
        home.mul(t).add(vec3(0, sin(t.mul(Math.PI)).mul(way).mul(0.16), 0)),
        vec3(0, wind, 0)
      );
      return path
        .add(across.mul(cos(round).mul(spread)))
        .add(upward.mul(sin(round).mul(spread).add(flutter)))
        .add(pull.mul(mix(float(1), float(RING_FOLLOW), t)));
    },
    (t) => mix(float(0.022), float(0.011), t).mul(U.hit.mul(0.5).add(1)),
    [0.05, 1, 0.02]
  );
  const filamentMat = glassMaterial({
    film: [280, 820],
    metalness: 1,
    roughness: 0.16,
  });
  filamentMat.positionNode = filament;
  const tint = mix(violet, cyan, node.mod(2));
  filamentMat.colorNode = mix(vec3(0.95), tint, 0.5);
  // Light runs out from the core along the filaments.
  const spark = strandAt
    .sub(U.time.mul(0.32).add(node.mul(0.25)).add(fibre.mul(0.12)).fract())
    .div(0.06);
  filamentMat.emissiveNode = tint.mul(
    spark
      .mul(spark)
      .negate()
      .exp()
      .mul(1.2)
      .add(smoothstep(0.35, 0, strandAt).mul(0.5))
      .add(tension.mul(1.1))
      .add(U.hit.mul(0.45))
      .add(0.05)
  );
  group.add(
    new THREE.InstancedMesh(
      solids.strand({ reach: 1.25, segments: 112, sides: 8 }),
      filamentMat,
      NODES * FIBRES
    )
  );

  const ringGeo = new THREE.TorusGeometry(NODE_RADIUS + 0.02, 0.034, 20, 96);
  const ringMats = [violet, cyan].map((light) =>
    lightPipe(light.mul(float(0.42).add(U.hit.mul(0.5)).add(tension.mul(1.2))))
  );
  const rings = homes.map((at, i) => {
    const ring = new THREE.Mesh(ringGeo, ringMats[i % 2]);
    ring.position.copy(at);
    ring.lookAt(0, 0, 0);
    group.add(ring);
    return { home: at, ring };
  });

  // The core morphs: a drop of glass whose surface swells and folds as it turns.
  const coreMat = glassMaterial({ film: [320, 700], roughness: 0.08 });
  coreMat.positionNode = displace((p, n) =>
    n.mul(
      mx_noise_float(p.mul(6).add(U.time.mul(0.5))).mul(
        float(0.045).add(U.chaos.mul(0.05)).add(tension.mul(0.05))
      )
    )
  );
  coreMat.colorNode = mix(vec3(0.95), accent, 0.55);
  coreMat.emissiveNode = accent.mul(
    float(0.34).add(U.hit.mul(0.95)).add(tension.mul(1.2))
  );
  const core = new THREE.Mesh(new THREE.IcosahedronGeometry(0.21, 14), coreMat);
  group.add(core);
  group.rotation.x = 0.24;

  const follower = followHand(hand, stage, id);
  // The core's place and speed in the stage's frame round the vortex's centre, so the vortex's own
  // turn does not carry it round.
  const at = new THREE.Vector3();
  const speed = new THREE.Vector3();
  const goal = new THREE.Vector3();
  const toGroup = new THREE.Quaternion();
  const lookAt = new THREE.Vector3();
  let spin = 0;

  const reach = (out: Vector3): Vector3 => {
    out
      .copy(hand.point)
      .sub(group.position)
      .divideScalar(group.scale.x || 1);
    return out.length() > PULL_MAX ? out.setLength(PULL_MAX) : out;
  };

  const stepCore = (dt: number): void => {
    const now = follower.step();
    if (now.held) {
      reach(goal);
      const follow = 1 - Math.exp(-HOLD_FOLLOW * dt);
      speed
        .copy(goal)
        .sub(at)
        .multiplyScalar(follow / Math.max(dt, 1e-4));
      at.lerp(goal, follow);
    } else {
      if (now.released) {
        speed.copy(hand.velocity).divideScalar(group.scale.x || 1);
        if (speed.length() > MAX_FLING) {
          speed.setLength(MAX_FLING);
        }
      }
      if (now.hit) {
        speed.set(HIT_FLING, 0, HIT_FLING * 0.4);
        follower.flash(0.3);
      }
      for (let left = dt; left > 0; left -= STEP) {
        const h = Math.min(STEP, left);
        speed.addScaledVector(at, -SPRING * h);
        speed.multiplyScalar(Math.exp(-DAMPING * h));
        at.addScaledVector(speed, h);
      }
      if (at.lengthSq() < REST * REST && speed.lengthSq() < REST * REST) {
        at.set(0, 0, 0);
        speed.set(0, 0, 0);
      }
    }
    toGroup.copy(group.quaternion).invert();
    pull.value.copy(at).applyQuaternion(toGroup);
    tension.value = Math.min(1, at.length() / PULL_MAX);
    core.position.copy(pull.value);
    for (const { home: rest, ring } of rings) {
      ring.position.copy(rest).addScaledVector(pull.value, RING_FOLLOW);
      ring.lookAt(core.getWorldPosition(lookAt));
    }
  };

  return {
    busy: () => follower.holding() || at.lengthSq() > 0 || speed.lengthSq() > 0,
    update: (dt, moving) => {
      if (moving) {
        group.rotation.y += dt * 0.22;
        spin += dt;
      }
      // The core turns faster as it flies.
      spin += dt * speed.length() * 0.8;
      core.rotation.set(0, -spin * 0.48, spin * 0.24);
      stepCore(dt);
    },
  };
};

export default vortex;
