// Resolvent: optimal transport drawn as light. Strands carry each slice of a source spectrum to its
// place in the target along the cheapest path; in one dimension that map is monotone, so no two
// strands ever cross. Formant warps the target distribution, Open bows the paths, and pulses run
// from source to target as the spectrum moves. A hand moves partials as the plug-in does: held, it
// is a tone the nearby strands glide into, lighting as they land, still in order; let go and they
// glide home. A tap resolves the chord: every strand lands on its nearest tone of a major chord, the
// chord's tones lighting on the target's rail, then lets go.

import type { Node } from "three/webgpu";

import { followHand, handInGroup } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const STRANDS = 28;
const X = 1.3;
// How far along the target a held hand reaches, and how much of the way it pulls a strand at the
// hand. Under 1, the strands keep their order.
const WELL_REACH = 0.4;
const WELL_PULL = 0.9;
// How quickly a strand glides to the hand's tone, how quickly the tone follows the hand, and how
// quickly the strands glide home after.
const WELL_RISE = 6;
const WELL_FOLLOW = 10;
const WELL_FALL = 3;
// The chord a tap resolves to, in semitones up the target's span, and how much of the way each
// strand lands on its nearest tone: under 1, the strands keep their order.
const CHORD = [0, 4, 7, 12] as const;
const CHORD_SPAN = 12;
const CHORD_LOW = -0.85;
const CHORD_HIGH = 0.85;
const RESOLVE = 0.92;
// The resolve's glide in, how long it holds the chord, and how quickly it lets go.
const RESOLVE_IN = 0.3;
const RESOLVE_HOLD = 0.6;
const RESOLVE_TAU = 0.7;
const LAND_FLASH = 0.3;
const REST = 1e-3;

const geodesic: FormBuilder = ({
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
    step,
    fract,
    sin,
    cos,
    abs,
    sign,
    exp,
    pow,
    cross,
    normalize,
    uniform,
    instanceIndex,
    positionGeometry,
    positionLocal,
    PI,
  } = TSL;
  const { deform, printIn, glassMaterial, wireMaterial } = helpers;
  const citrine = vec3(1, 0.82, 0.3);
  const teal = vec3(0.16, 0.86, 0.82);
  const wellY = uniform(0);
  const well = uniform(0);
  const resolve = uniform(0);
  const tones = CHORD.map(
    (semitone) => CHORD_LOW + ((CHORD_HIGH - CHORD_LOW) * semitone) / CHORD_SPAN
  );

  // The nearest of the chord's tones to y: monotone, so mixing it in keeps the strands' order.
  const nearestTone = (y: Node<"float">): Node<"float"> => {
    let out: Node<"float"> = float(tones[0]);
    for (let k = 1; k < tones.length; k += 1) {
      out = out.add(
        step((tones[k - 1] + tones[k]) / 2, y).mul(tones[k] - tones[k - 1])
      );
    }
    return out;
  };

  const ends = (u: Node<"float">) => {
    const s = u.mul(2).sub(1);
    const e = mix(float(0.45), float(2.2), U.formant);
    const target = sign(s).mul(pow(abs(s), e));
    const wobble = sin(U.bars.mul(PI.div(2)).add(u.mul(6)))
      .mul(0.06)
      .mul(U.chaos);
    const free = target.add(wobble).mul(0.95);
    const off = free.sub(wellY);
    const pull = exp(off.mul(off).div(-(WELL_REACH ** 2))).mul(well);
    const pulled = free.sub(off.mul(pull.mul(WELL_PULL)));
    return {
      pull,
      ys: s.mul(0.95),
      yt: mix(pulled, nearestTone(pulled), resolve.mul(RESOLVE)),
    };
  };

  const uOf = (index: typeof instanceIndex) =>
    index.toFloat().add(0.5).div(STRANDS);

  // A strand of the geometry's tube, bent along its path: t runs source → target, and the unit
  // circle of the cylinder's cross-section is laid across the path's analytic tangent.
  const strand = (radius: number) =>
    Fn(() => {
      const u = uOf(instanceIndex);
      const { ys, yt } = ends(u);
      const t = positionGeometry.y.add(0.5);
      const ease = smoothstep(0, 1, t);
      const bow = mix(float(0.5), float(1.6), U.open).mul(u.sub(0.5));
      const centre = vec3(
        mix(float(-X), float(X), t),
        mix(ys, yt, ease),
        sin(PI.mul(t)).mul(bow)
      );
      const tangent = normalize(
        vec3(
          2 * X,
          yt.sub(ys).mul(t.mul(6).mul(float(1).sub(t))),
          PI.mul(cos(PI.mul(t))).mul(bow)
        )
      );
      const n1 = normalize(cross(tangent, vec3(0, 0, 1)));
      const n2 = cross(tangent, n1);
      const r = float(radius).mul(float(1).add(U.hit.mul(1.5)));
      return deform(
        centre
          .add(n1.mul(positionGeometry.x.mul(r)))
          .add(n2.mul(positionGeometry.z.mul(r)))
      );
    })();

  const strandMat = new THREE.MeshStandardNodeMaterial({
    color: 0x1a_1a_22,
    flatShading: true,
    metalness: 0.6,
    roughness: 0.3,
  });
  strandMat.positionNode = strand(0.013);
  const seam = printIn(strandMat, solid);
  const t = positionGeometry.y.add(0.5);
  const u = uOf(instanceIndex);
  const pulse = pow(fract(t.sub(U.time.mul(0.22)).sub(u.mul(0.37))), float(10));
  // A strand glides into the hand's tone lit toward where it lands.
  const landing = ends(u).pull.mul(t).mul(2.2);
  strandMat.emissiveNode = mix(teal, citrine, t)
    .mul(
      float(0.16)
        .add(pulse.mul(1.4))
        .add(U.hit.mul(0.6))
        .add(resolve.mul(t).mul(0.5))
    )
    .add(citrine.mul(landing))
    .add(accent.mul(seam.mul(1.6)));
  const strands = new THREE.InstancedMesh(
    new THREE.CylinderGeometry(1, 1, 1, 8, 160, true),
    strandMat,
    STRANDS
  );
  const wire = new THREE.InstancedMesh(
    new THREE.CylinderGeometry(1, 1, 1, 3, 32, true),
    wireMaterial(teal, wireOpacity),
    STRANDS
  );
  wire.material.positionNode = strand(0.03);

  // The two distributions' samples: a bead where each strand leaves and where it lands.
  const isTarget = step(STRANDS - 0.5, instanceIndex.toFloat());
  const beadEnds = ends(
    instanceIndex.toFloat().sub(isTarget.mul(STRANDS)).add(0.5).div(STRANDS)
  );
  const beadMat = glassMaterial({ roughness: 0.12 });
  beadMat.positionNode = Fn(() => {
    const centre = vec3(
      mix(float(-X), float(X), isTarget),
      mix(beadEnds.ys, beadEnds.yt, isTarget),
      0
    );
    return deform(
      positionGeometry.mul(float(0.034).add(U.hit.mul(0.02))).add(centre)
    );
  })();
  beadMat.emissiveNode = mix(teal, citrine, isTarget)
    .mul(0.5)
    .add(citrine.mul(beadEnds.pull.mul(isTarget).mul(1.4)))
    .add(accent.mul(printIn(beadMat, solid).mul(1.6)));
  const beads = new THREE.InstancedMesh(
    new THREE.IcosahedronGeometry(1, 2),
    beadMat,
    STRANDS * 2
  );

  const railMat = new THREE.MeshStandardNodeMaterial({
    color: 0x0c_0c_12,
    metalness: 0.4,
    roughness: 0.4,
  });
  railMat.emissiveNode = mix(teal, citrine, step(0, TSL.positionWorld.x))
    .mul(0.45)
    .add(accent.mul(printIn(railMat, solid)));
  const rails = [-X, X].map((x) => {
    const rail = new THREE.Mesh(
      new THREE.CylinderGeometry(0.009, 0.009, 2.05, 12, 1),
      railMat
    );
    rail.position.x = x;
    return rail;
  });

  // The chord's tones, collars on the target's rail that light as a tap resolves to them.
  const toneMat = new THREE.MeshStandardNodeMaterial({
    color: 0x14_12_0c,
    metalness: 0.5,
    roughness: 0.3,
  });
  toneMat.positionNode = deform(positionLocal);
  toneMat.emissiveNode = citrine
    .mul(float(0.12).add(resolve.mul(1.8)))
    .add(accent.mul(printIn(toneMat, solid)));
  const toneRing = new THREE.TorusGeometry(0.05, 0.007, 8, 48);
  const collars = tones.map((y) => {
    const collar = new THREE.Mesh(toneRing, toneMat);
    collar.position.set(X, y, 0);
    collar.rotation.x = Math.PI / 2;
    return collar;
  });
  for (const m of [strands, wire, beads]) {
    m.frustumCulled = false;
  }
  group.add(strands, wire, beads, ...rails, ...collars);
  group.rotation.set(0.18, -0.38, 0);

  const follower = followHand(hand, stage, id);
  const toGroup = new THREE.Quaternion();
  const point = new THREE.Vector3();
  const flick = new THREE.Vector3();
  const eye = new THREE.Vector3();
  // Seconds since a tap resolved the chord; below 0, none is resolving.
  let resolveAge = -1;

  const play = (dt: number): void => {
    const now = follower.step();
    if (now.held) {
      handInGroup(hand, group, toGroup, point, flick, eye);
      const goal = Math.max(-0.95, Math.min(0.95, point.y));
      wellY.value =
        well.value > REST
          ? wellY.value +
            (goal - wellY.value) * (1 - Math.exp(-WELL_FOLLOW * dt))
          : goal;
      well.value += (1 - well.value) * (1 - Math.exp(-WELL_RISE * dt));
    } else if (well.value > 0) {
      well.value *= Math.exp(-WELL_FALL * dt);
      if (well.value < REST) {
        well.value = 0;
      }
    }
    if (now.tapped || now.hit) {
      resolveAge = 0;
    }
    if (resolveAge >= 0) {
      const was = resolveAge;
      resolveAge += dt;
      if (resolveAge < RESOLVE_IN) {
        const x = resolveAge / RESOLVE_IN;
        resolve.value = x * x * (3 - 2 * x);
      } else if (resolveAge < RESOLVE_IN + RESOLVE_HOLD) {
        resolve.value = 1;
        if (was < RESOLVE_IN) {
          follower.flash(LAND_FLASH);
        }
      } else {
        resolve.value = Math.exp(
          -(resolveAge - RESOLVE_IN - RESOLVE_HOLD) / RESOLVE_TAU
        );
        if (resolve.value < REST) {
          resolve.value = 0;
          resolveAge = -1;
        }
      }
    }
  };

  return {
    busy: () => follower.holding() || well.value > 0 || resolveAge >= 0,
    update: play,
  };
};

export default geodesic;
