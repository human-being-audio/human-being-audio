// Sendust: a tape loop whose straight run passes under four heads, which echo in its Dotted pattern
// at a quarter-note base. A hand plays it as the tape echo it is. A tap prints a pulse on the tape
// at the record head; it runs under the heads, each flashing as it passes, and the last feeds it
// back to the record head, quieter, to come round again. Holding opens the feedback past unity, so
// the repeats grow until the tape saturates and howls: it warms, warps and the heads shake.
// Dragging sideways meanwhile rides the tape's speed, as a dub engineer rides a tape echo's motor.
// Letting go closes the feedback and the repeats die away.

import type { CatmullRomCurve3, Node } from "three/webgpu";

import { followHand } from "./hand.ts";
import type { FormBuilder, ThreeWebGpuModule } from "./index.ts";

const PITCH = 0.34;
const TAP = 3 / 16;
const BASE = -0.47;
// A pulse moves one head on in a dotted sixteenth at the plug-in's tempo, kept in this range (s).
const GAP_BARS = TAP / 2;
const GAP_MIN = 0.12;
const GAP_MAX = 0.32;
// Pulses on the tape at once: a few repeats each of a quick run of taps.
const PULSES = 12;
// A pulse runs from the record head (0) under the heads (about 1 to 4, measured on the tape) and is
// erased over this far past the last.
const ERASE = 0.9;
const DEAD = 0.03;
// What a tap and the dock's Hit print.
const TAP_LEVEL = 0.75;
const HIT_LEVEL = 1;
// Each repeat comes back at this share of the last, tape saturation holding a runaway to SATURATE.
const FEEDBACK_REST = 0.55;
const FEEDBACK_HELD = 1.6;
const FEEDBACK_RISE = 2.5;
const SATURATE = 1.8;
// Each head's share of what passes under it.
const HEAD_GAIN = [1, 0.85, 0.72, 0.6] as const;
// A drag across the whole shot doubles or halves the tape's speed; the motor follows a hand quickly
// and drifts back on its own.
const SPEED_RANGE = 1;
const SPEED_FOLLOW = 6;
const SPEED_RETURN = 1.6;
const REST = 1e-3;

// A straight playback run and a loose return.
const loopPath = (THREE: ThreeWebGpuModule): CatmullRomCurve3 =>
  new THREE.CatmullRomCurve3(
    [
      [-0.73, BASE, 0],
      [0, BASE, 0],
      [0.73, BASE, 0],
      [1.09, -0.32, -0.05],
      [1.02, 0.05, -0.15],
      [0.45, 0.33, -0.31],
      [-0.38, 0.747, 0.04],
      [-0.86, 0.5, 0.29],
      [-1.1, -0.14, 0.13],
    ].map(([x, y, z]) => new THREE.Vector3(x, y, z)),
    true
  );

// Roll the broad face of the tape towards the viewer as it crests, keeping the same cross section
// all the way round. `along` is each ring's place on the loop measured from `seam`, the one place
// it jumps from 1 back to 0.
const ribbon = (
  THREE: ThreeWebGpuModule,
  path: CatmullRomCurve3,
  steps: number,
  sides: number,
  seam: number
) => {
  const points: number[] = [];
  const along: number[] = [];
  const indices: number[] = [];
  const normal = new THREE.Vector3();
  const across = new THREE.Vector3();
  const vertex = new THREE.Vector3();
  for (let i = 0; i < steps; i += 1) {
    const p = path.getPointAt(i / steps);
    const tangent = path.getTangentAt(i / steps);
    normal
      .set(tangent.y, -tangent.x, 0)
      .normalize()
      .applyAxisAngle(tangent, p.y * 1.46 + 0.43 + p.x * (p.y - BASE) * 0.48);
    across.crossVectors(normal, tangent);
    const t = (((i / steps - seam) % 1) + 1) % 1;
    for (let j = 0; j < sides; j += 1) {
      const a = (j * Math.PI * 2) / sides;
      vertex
        .copy(p)
        .addScaledVector(normal, 0.029 * Math.cos(a))
        .addScaledVector(across, 0.145 * Math.sin(a));
      points.push(vertex.x, vertex.y, vertex.z);
      along.push(t);
      const k = i * sides + j;
      const l = i * sides + ((j + 1) % sides);
      const next = ((i + 1) % steps) * sides;
      indices.push(k, next + j, l, l, next + j, next + ((j + 1) % sides));
    }
  }
  const geometry = new THREE.BufferGeometry();
  geometry.setAttribute(
    "position",
    new THREE.Float32BufferAttribute(points, 3)
  );
  geometry.setAttribute("along", new THREE.Float32BufferAttribute(along, 1));
  geometry.setIndex(indices);
  geometry.computeVertexNormals();
  return geometry;
};

// Where each head reads the run, as a share of the loop: the point under its centre.
const headStations = (path: CatmullRomCurve3): number[] => {
  const samples = 4000;
  return HEAD_GAIN.map((_, n) => {
    const x = (n - 1.5) * PITCH;
    let best = 0;
    let bestGap = Number.POSITIVE_INFINITY;
    for (let i = 0; i <= samples / 2; i += 1) {
      const p = path.getPointAt(i / samples);
      const gap = Math.abs(p.x - x) + Math.abs(p.y - BASE) * 4;
      if (gap < bestGap) {
        bestGap = gap;
        best = i / samples;
      }
    }
    return best;
  });
};

interface Pulse {
  // Heads travelled from the record head, and its level before the record and erase heads shape it.
  at: number;
  level: number;
  fedBack: boolean;
  live: boolean;
}

const wrap = (u: number): number => ((u % 1) + 1) % 1;
const smoothstep = (x: number, lo: number, hi: number): number => {
  const t = Math.min(1, Math.max(0, (x - lo) / (hi - lo)));
  return t * t * (3 - 2 * t);
};

const spools: FormBuilder = ({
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
    vec3,
    float,
    abs,
    exp,
    fract,
    sin,
    mix,
    attribute,
    instanceIndex,
    positionGeometry,
    smoothstep: smooth,
    uniform,
    uniformArray,
  } = TSL;
  const { printIn, wireMaterial, displace, glassMaterial, filmThickness } =
    helpers;

  const path = loopPath(THREE);
  const loopLength = path.getLength();
  const stations = headStations(path);
  const first = stations[0] ?? 0;
  const last = stations[3] ?? 0;
  const gapU = (last - first) / 3;
  const record = wrap(first - gapU);
  // Each head's place in heads travelled from the record head.
  const headAt = stations.map((u) => wrap(u - record) / gapU);
  // The loop's one seam sits halfway round the return, where no pulse is left to see.
  const seam = wrap(last + (1 - wrap(last - record)) / 2);

  // Each pulse's place on the loop (from the seam) and how bright it shows, each head's flash, and
  // how hot the loop runs: past a tap's level it is feeding back.
  const pulseAt: number[] = Array.from({ length: PULSES }, () => 0);
  const pulseShown: number[] = Array.from({ length: PULSES }, () => 0);
  const headFlash: number[] = [0, 0, 0, 0];
  const pulseAtNode = uniformArray<"float">(pulseAt, "float");
  const pulseShownNode = uniformArray<"float">(pulseShown, "float");
  const headFlashNode = uniformArray<"float">(headFlash, "float");
  const heat = uniform(0);
  const howl = smooth(0.95, 1.5, heat);

  const along = attribute<"float">("along", "float");
  let pulseGlow: Node<"float"> = float(0);
  for (let k = 0; k < PULSES; k += 1) {
    const gap = along.sub(pulseAtNode.element(k)).mul(loopLength).div(0.09);
    pulseGlow = pulseGlow.add(
      pulseShownNode.element(k).mul(exp(gap.mul(gap).negate()))
    );
  }
  // Howling, the tape warps in a wave that runs along it.
  const { position, shaded } = displace((p) =>
    vec3(0, 1, 0.35).mul(
      sin(p.x.mul(7.3).add(p.y.mul(5.1)).sub(U.time.mul(13)))
        .mul(0.03)
        .mul(howl)
    )
  );

  const tape = glassMaterial({
    color: 0xff_dd_ab,
    roughness: 0.19,
    iridescence: 0.58,
  });
  tape.positionNode = shaded;
  tape.iridescenceThicknessNode = filmThickness(240, 740);
  const pass = fract(U.bars).div(TAP).sub(2.5).mul(PITCH);
  const light = exp(abs(positionGeometry.x.sub(pass)).mul(-12)).mul(
    float(1).sub(smooth(BASE, BASE + 0.18, positionGeometry.y))
  );
  const hot = vec3(1, 0.48, 0.13);
  tape.emissiveNode = accent
    .mul(float(0.128).add(light.mul(3)).add(U.hit).add(printIn(tape, solid)))
    .add(mix(vec3(1, 0.92, 0.8), hot, howl).mul(pulseGlow.mul(3.4)))
    .add(hot.mul(howl.mul(0.35)));
  const loop = new THREE.Mesh(ribbon(THREE, path, 112, 14, seam), tape);
  const wire = new THREE.Mesh(
    ribbon(THREE, path, 48, 4, seam),
    wireMaterial(accent, wireOpacity)
  );
  wire.material.positionNode = position;

  const i = instanceIndex.toFloat();
  // Howling, the heads shake.
  const shake = displace(() =>
    vec3(
      sin(U.time.mul(61).add(i.mul(1.7))),
      sin(U.time.mul(47).add(i.mul(2.3))).mul(0.5),
      0
    )
      .mul(0.007)
      .mul(howl)
  );
  const glass = glassMaterial({ color: 0xff_f6_f0, roughness: 0.16 });
  glass.positionNode = shake.shaded;
  glass.iridescenceThicknessNode = filmThickness(300, 760);
  const age = fract(U.bars.sub(i.add(1).mul(TAP)));
  const echo = exp(age.mul(-19)).mul(float(1).sub(i.mul(0.18)));
  const warmth = mix(vec3(1, 0.48, 0.13), vec3(0.31, 0.83, 0.98), i.div(3));
  glass.emissiveNode = warmth
    .mul(
      float(0.23)
        .add(echo.mul(2.4))
        .add(U.hit)
        .add(headFlashNode.element(instanceIndex.toUint()).mul(3.2))
    )
    .add(accent.mul(printIn(glass, solid)));
  const heads = new THREE.InstancedMesh(
    new addons.RoundedBoxGeometry(0.164, 1, 0.33, 2, 0.045),
    glass,
    4
  );
  heads.name = "Echoes";
  const m = new THREE.Matrix4();
  for (let n = 0; n < 4; n += 1) {
    const h = 0.755 * 0.76 ** n;
    m.makeRotationZ(-0.32).scale(new THREE.Vector3(1, h, 1));
    m.setPosition((n - 1.5) * PITCH, 0.054 - 0.065 * n, 0);
    heads.setMatrixAt(n, m);
  }
  group.add(loop, heads, wire);
  let azimuth = 0;
  loop.onBeforeRender = (_renderer, _scene, camera) => {
    azimuth = Math.atan2(camera.position.x, camera.position.z);
  };

  const pulses: Pulse[] = Array.from({ length: PULSES }, () => ({
    at: 0,
    fedBack: false,
    level: 0,
    live: false,
  }));
  const follower = followHand(hand, stage, id);
  let feedback = FEEDBACK_REST;
  let speed = 1;
  let hottest = 0;

  // A free slot, else the quietest: a runaway never runs out of tape.
  const print = (level: number, at: number): void => {
    let [slot] = pulses;
    for (const pulse of pulses) {
      if (!pulse.live) {
        slot = pulse;
        break;
      }
      if (pulse.level < slot.level) {
        slot = pulse;
      }
    }
    slot.at = at;
    slot.level = level;
    slot.fedBack = false;
    slot.live = true;
  };

  const stepTape = (held: boolean, dt: number): void => {
    const goal = held
      ? 2 ** (Math.max(-1, Math.min(1, hand.dragX)) * SPEED_RANGE)
      : 1;
    speed +=
      (goal - speed) *
      (1 - Math.exp(-(held ? SPEED_FOLLOW : SPEED_RETURN) * dt));
    if (Math.abs(speed - 1) < REST && !held) {
      speed = 1;
    }
    feedback +=
      ((held ? FEEDBACK_HELD : FEEDBACK_REST) - feedback) *
      (1 - Math.exp(-FEEDBACK_RISE * dt));
    const bpm = stage.bpm > 0 ? stage.bpm : 120;
    const gapSeconds = Math.min(
      GAP_MAX,
      Math.max(GAP_MIN, (GAP_BARS * 240) / bpm)
    );
    const travel = (speed * dt) / gapSeconds;
    const lastHead = headAt[3] ?? 4;
    for (const pulse of pulses) {
      if (pulse.live) {
        pulse.at += travel;
        // The last head feeds what it reads back to the record head.
        if (!pulse.fedBack && pulse.at >= lastHead) {
          pulse.fedBack = true;
          const level =
            SATURATE * Math.tanh((pulse.level * feedback) / SATURATE);
          if (level > DEAD) {
            print(level, pulse.at - lastHead);
          }
        }
        pulse.live = pulse.at < lastHead + ERASE;
      }
    }
  };

  const showTape = (dt: number): void => {
    let loudest = 0;
    const lastHead = headAt[3] ?? 4;
    headFlash.fill(0);
    for (const [k, pulse] of pulses.entries()) {
      // The erase head wipes it once it has passed the last.
      const shown = pulse.live
        ? pulse.level *
          (1 - smoothstep(pulse.at, lastHead + 0.15, lastHead + ERASE))
        : 0;
      pulseShown[k] = shown;
      pulseAt[k] = wrap(record + pulse.at * gapU - seam);
      loudest = Math.max(loudest, shown);
      for (const [n, gain] of HEAD_GAIN.entries()) {
        const off = (pulse.at - (headAt[n] ?? n + 1)) / 0.3;
        headFlash[n] =
          (headFlash[n] ?? 0) + shown * gain * Math.exp(-off * off);
      }
    }
    hottest +=
      (loudest - hottest) * (1 - Math.exp(-(loudest > hottest ? 8 : 2) * dt));
    if (hottest < REST) {
      hottest = 0;
    }
    heat.value = hottest;
  };

  return {
    busy: () =>
      follower.holding() ||
      pulses.some((pulse) => pulse.live) ||
      speed !== 1 ||
      hottest > 0,
    update: (dt) => {
      const now = follower.step();
      if (now.pressed) {
        print(TAP_LEVEL, 0);
        follower.flash(0.3);
      }
      if (now.hit) {
        print(HIT_LEVEL, 0);
      }
      stepTape(now.held, dt);
      showTape(dt);
      group.rotation.set(
        0.16,
        azimuth - 0.38 + Math.sin(U.time.value * 0.39) * 0.21,
        0.035,
        "YXZ"
      );
    },
  };
};
export default spools;
