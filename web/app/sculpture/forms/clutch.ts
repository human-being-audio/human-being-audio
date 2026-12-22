// Hatflux: a pair of hi-hats on their rod, turned bronze whose lathe grooves catch the light. The
// clutch lifts the top one off the beat and drops it shut on it; a strike tilts it where it was
// hit, and the plate rocks and rings until the metal gives its energy up. Open sets how far they
// part. Holding presses a hand on the plate: it closes and falls quiet.

import type { BufferGeometry, NodeMaterial } from "three/webgpu";

import { followHand, handInGroup } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const EDGE = 1.42;
const TURNS = 160;
// The bow from the bell's hole to the edge: radius and height.
const BOW: readonly (readonly [number, number])[] = [
  [0.075, 0.3],
  [0.16, 0.298],
  [0.27, 0.27],
  [0.36, 0.215],
  [0.43, 0.178],
  [0.7, 0.128],
  [1, 0.066],
  [1.25, 0.018],
  [EDGE, -0.012],
];
const GROOVES = 34;
// How far a groove leans the light, as a slope.
const GROOVE = 0.16;
const THICK = 0.012;
// The plate rocks at this rate (Hz) and loses its tilt and its ring this fast (1/s).
const ROCK_HZ = 1.7;
const ROCK_FALL = 1.5;
const RING_FALL = 1.2;
const HUSH = 9;
const TILT = 0.17;
const REST = 1e-3;

const clutch: FormBuilder = ({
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
    exp,
    mix,
    normalView,
    positionGeometry,
    positionLocal,
    sin,
    transformNormalToView,
    uniform,
    uv,
    vec3,
  } = TSL;
  const { deform, displace, glassMaterial } = helpers;
  const ring = uniform(0);
  const struckAt = uniform(new THREE.Vector2(1, 0));

  const bow = new THREE.SplineCurve(
    BOW.map(([r, y]) => new THREE.Vector2(r, y))
  );
  const upper = Array.from({ length: 97 }, (_, i) => bow.getPoint(i / 96));
  const lower = upper
    .filter((_, i) => i % 8 === 0)
    .toReversed()
    .map((p) => new THREE.Vector2(p.x, p.y - THICK));
  const plate = new THREE.LatheGeometry(
    [...lower.toReversed(), ...upper.toReversed()],
    TURNS
  );

  // The ring runs out from the strike as the plate's own bending waves.
  const bronze = glassMaterial({
    anisotropy: 0.85,
    clearcoat: 0.35,
    clearcoatRoughness: 0.22,
    film: [240, 520],
    iridescence: 0.4,
    metalness: 1,
    roughness: 0.27,
  });
  bronze.positionNode = displace((p) => {
    const r = p.xz.length();
    const wave = sin(p.xz.dot(struckAt).mul(9).sub(U.time.mul(26)))
      .add(sin(r.mul(15).sub(U.time.mul(19))))
      .mul(r.div(EDGE).pow(2));
    return vec3(0, wave.mul(ring).mul(0.012), 0);
  });
  // The lathe's grooves lean the light in and out along the radius; they are far finer than the
  // plate's triangles.
  const radial = vec3(positionGeometry.x, 0, positionGeometry.z);
  const groove = cos(radial.length().mul(GROOVES * Math.PI * 2)).mul(GROOVE);
  bronze.normalNode = normalView
    .add(transformNormalToView(radial.normalize()).mul(groove))
    .normalize();
  bronze.colorNode = mix(
    vec3(1, 0.62, 0.26),
    mix(vec3(1, 0.78, 0.45), accent, 0.35),
    sin(uv().y.mul(140)).mul(0.5).add(0.5).mul(0.6)
  );
  bronze.emissiveNode = accent.mul(
    exp(positionLocal.xz.length().sub(EDGE).mul(12))
      .mul(ring.mul(1.1).add(U.hit.mul(0.4)))
      .add(0.012)
  );
  const top = new THREE.Mesh(plate, bronze);
  const bottom = new THREE.Mesh(plate, bronze);
  bottom.rotation.x = Math.PI;

  const steel = glassMaterial({
    clearcoat: 0,
    color: 0xc9_cc_d8,
    iridescence: 0,
    metalness: 1,
    roughness: 0.2,
  });
  steel.positionNode = deform(positionLocal);
  const felt = new THREE.MeshStandardNodeMaterial({
    color: 0x1b_1a_22,
    roughness: 0.95,
  });
  felt.positionNode = deform(positionLocal);
  const rod = new THREE.Mesh(
    new THREE.CapsuleGeometry(0.036, 2.5, 6, 24, 24),
    steel
  );
  // The clutch over the top plate: felts either side of the bell, a knurled barrel, a wing nut.
  const washer = solids.turned([
    [0.04, 0],
    [0.145, 0],
    [0.16, 0.014],
    [0.16, 0.05],
    [0.145, 0.064],
    [0.04, 0.064],
  ]);
  const barrel = new THREE.CylinderGeometry(0.082, 0.082, 0.26, 128, 1);
  const rim = barrel.getAttribute("position");
  for (let i = 0; i < rim.count; i += 1) {
    const x = rim.getX(i);
    const z = rim.getZ(i);
    const knurl = 1 + 0.05 * Math.cos(Math.atan2(z, x) * 32);
    rim.setXYZ(i, x * knurl, rim.getY(i), z * knurl);
  }
  barrel.computeVertexNormals();
  const cone = solids.turned([
    [0.04, -0.2],
    [0.24, -0.2],
    [0.26, -0.18],
    [0.2, -0.1],
    [0.12, 0],
    [0.04, 0],
  ]);
  const part = (
    geometry: BufferGeometry,
    material: NodeMaterial,
    y: number
  ) => {
    const mesh = new THREE.Mesh(geometry, material);
    mesh.position.y = y;
    return mesh;
  };
  const wing = part(
    new THREE.CapsuleGeometry(0.03, 0.2, 6, 16).rotateZ(Math.PI / 2),
    steel,
    0.68
  );
  wing.scale.z = 0.55;
  const hat = new THREE.Group();
  hat.add(
    top,
    part(washer, felt, 0.3),
    part(washer, felt, 0.2),
    part(barrel, steel, 0.5),
    wing
  );
  const stand = new THREE.Group();
  stand.add(bottom, part(washer, felt, -0.36), part(cone, steel, -0.36));
  group.add(rod, hat, stand);
  group.rotation.set(0.36, 0, -0.12);

  const follower = followHand(hand, stage, id);
  const turn = new THREE.Quaternion();
  const point = new THREE.Vector3();
  const flick = new THREE.Vector3();
  const eye = new THREE.Vector3();
  const axis = new THREE.Vector3(1, 0, 0);
  let tilt = 0;
  let swing = 0;
  let hush = 0;
  let step = -1;

  const strike = (level: number): void => {
    ring.value = Math.max(ring.value, level);
    tilt = level * TILT;
    swing = 0;
  };
  return {
    busy: () => follower.holding() || tilt > REST || ring.value > REST,
    update: (dt, moving) => {
      const now = follower.step();
      if (now.tapped || now.hit) {
        handInGroup(hand, group, turn, point, flick, eye);
        const far = Math.hypot(point.x, point.z) || 1;
        struckAt.value.set(point.x / far, point.z / far);
        axis.set(point.z / far, 0, -point.x / far);
        strike(1);
        follower.flash(0.45);
      }
      const eighth = Math.floor(U.bars.value * 8);
      if (moving && eighth !== step && tilt < REST * 20) {
        strike(eighth % 2 === 0 ? 0.16 : 0.34);
      }
      step = eighth;
      hush +=
        ((now.held && hand.held > 0.18 ? 1 : 0) - hush) *
        (1 - Math.exp(-HUSH * dt));
      const quiet = 1 + hush * HUSH;
      swing += dt * ROCK_HZ * Math.PI * 2;
      tilt *= Math.exp(-ROCK_FALL * quiet * dt);
      ring.value *= Math.exp(-RING_FALL * quiet * dt);
      // Shut on the beat, open off it: a rounded pulse twice a beat.
      const lift = Math.sin(U.bars.value * 4 * Math.PI) ** 2;
      const gap =
        (0.05 + 0.3 * U.open.value * (0.35 + 0.65 * lift)) * (1 - hush);
      hat.position.y = gap / 2 + 0.02;
      stand.position.y = -gap / 2 - 0.02;
      hat.setRotationFromAxisAngle(axis, tilt * Math.cos(swing));
      if (moving) {
        group.rotation.y += dt * 0.12;
      }
    },
  };
};

export default clutch;
