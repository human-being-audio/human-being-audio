// Torus Glide: a (2,3) torus knot, the pitch that keeps rising, around a locked sub-anchor ring.
// Swells run along the knot's tube and never stop rising: each fades in where the knot begins and
// out where it closes, so another is always on its way, as a Shepard-Risset glide's partials are.
// A hand stirs the glide: circling with the swells runs them faster, against them turns the rise
// into a fall, and a hand held still holds them. Let go and the glide coasts back to its own slow
// rise. The knot turns to face the player as the camera goes round; the anchor stays locked.

import { followHand, handInGroup } from "./hand.ts";
import type { FormBuilder } from "./index.ts";

const SWELLS = 9;
const SWELL_SHARP = 8;
const SWELL_DEPTH = 0.06;
const SWELL_DEPTH_FAST = 0.06;
// The glide, in swells a second: its own rise, how fast reads as fast, and the most it runs.
const RISE = 0.45;
const FAST = 3;
const MAX_GLIDE = 7;
// A (2,3) knot goes twice round its axis from end to end, so a swell crosses an angle of
// 4π / SWELLS each time the glide moves on one.
const TURNS = 2;
// How quickly the glide takes up the hand's stir, and how near the axis a stir still counts whole.
const STIR_FOLLOW = 14;
const STIR_NEAR = 0.32;
// Let go, it coasts back to its own rise.
const COAST_TAU = 1.4;
// On touch, where vertical drags scroll the page, a held press speeds the rise as well.
const TOUCH_RISE = 2.4;
const TOUCH_FROM = 0.12;
const TOUCH_FULL = 0.9;
const HIT_KICK = 3.5;
const TILT = 0.32;
const REST = 0.01;

const helix: FormBuilder = ({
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
  const { vec3, cos, sin, uniform, uv, PI, TWO_PI } = TSL;
  const {
    displace,
    printIn,
    filmThickness,
    glassMaterial,
    wireMaterial,
    spectrum,
  } = helpers;
  const cyan = vec3(0.28, 0.78, 0.96);

  // Where the swells are (0–1 per swell), and how fast they run (0 → 1 as they run fast).
  const glide = uniform(0);
  const speed = uniform(0);

  // uv.x runs 0 → 1 along the knot. The swells fade out where it closes, so none jumps at the seam.
  const along = uv().x;
  const crest = cos(along.mul(SWELLS).sub(glide).mul(TWO_PI)).mul(0.5).add(0.5);
  const swell = crest.pow(SWELL_SHARP).mul(sin(along.mul(PI)).pow(2));
  const depth = speed.mul(SWELL_DEPTH_FAST).add(SWELL_DEPTH);

  // The swells ride on the knot's normals; its shading stays the knot's own.
  const { position: pos, shaded } = displace((_p, n) =>
    n.mul(swell.mul(depth))
  );
  const mat = glassMaterial({
    color: 0xe6_f2_f8,
    metalness: 0.76,
    roughness: 0.12,
  });
  mat.positionNode = shaded;
  mat.iridescenceThicknessNode = filmThickness(260, 880);
  mat.emissiveNode = cyan
    .mul(0.1)
    .add(accent.mul(printIn(mat, solid).mul(1.6)))
    // A swell's colour climbs the spectrum as it climbs the knot, so the eye reads which way it goes.
    .add(spectrum(along.mul(0.78)).mul(swell.mul(speed.mul(2.4).add(1.6))));
  const knotMesh = new THREE.Mesh(
    new THREE.TorusKnotGeometry(0.76, 0.17, 400, 32, 2, 3),
    mat
  );
  const knotWire = new THREE.Mesh(
    new THREE.TorusKnotGeometry(0.76, 0.17, 140, 10, 2, 3),
    wireMaterial(cyan, wireOpacity)
  );
  knotWire.material.positionNode = pos;
  const anchorMat = new THREE.MeshStandardNodeMaterial({
    color: 0x0a_0d_12,
    metalness: 0.4,
    roughness: 0.3,
  });
  anchorMat.emissiveNode = vec3(0.3, 0.88, 0.65)
    .mul(0.9)
    .add(accent.mul(printIn(anchorMat, solid)));
  const anchor = new THREE.Mesh(
    new THREE.TorusGeometry(0.46, 0.03, 12, 192),
    anchorMat
  );
  anchor.rotation.x = Math.PI * 0.5;
  group.add(knotMesh, knotWire, anchor);

  const up = new THREE.Vector3(0, 1, 0);
  const tilt = new THREE.Quaternion();
  const yaw = new THREE.Quaternion();
  const xAxis = new THREE.Vector3(1, 0, 0);
  let azimuth = 0;
  knotMesh.onBeforeRender = (_renderer, _scene, camera) => {
    azimuth = Math.atan2(camera.position.x, camera.position.z);
  };

  const follower = followHand(hand, stage, id);
  const toGroup = new THREE.Quaternion();
  const point = new THREE.Vector3();
  const flick = new THREE.Vector3();
  const eye = new THREE.Vector3();
  let rate = RISE;
  let rest = RISE;

  // The glide that carries the swells round with the hand: its turn about the knot's axis, as the
  // player sees it, in swells a second.
  const stir = (): number => {
    handInGroup(hand, group, toGroup, point, flick, eye);
    const near = Math.max(
      point.x * point.x + point.y * point.y,
      STIR_NEAR * STIR_NEAR
    );
    const omega = (point.x * flick.y - point.y * flick.x) / near;
    return (omega * SWELLS) / (2 * Math.PI * TURNS);
  };

  const stepGlide = (dt: number): void => {
    const now = follower.step();
    if (now.held) {
      let goal = stir();
      if (hand.touch) {
        goal +=
          TOUCH_RISE *
          THREE.MathUtils.smoothstep(hand.held, TOUCH_FROM, TOUCH_FULL);
      }
      rate += (goal - rate) * (1 - Math.exp(-STIR_FOLLOW * dt));
    } else {
      rate += (rest - rate) * (1 - Math.exp(-dt / COAST_TAU));
    }
    if (now.hit) {
      rate += HIT_KICK;
      follower.flash(0.3);
    }
    rate = THREE.MathUtils.clamp(rate, -MAX_GLIDE, MAX_GLIDE);
    glide.value = (((glide.value + rate * dt) % 1) + 1) % 1;
    speed.value = Math.min(1, Math.abs(rate) / FAST);
  };

  return {
    busy: () => follower.holding() || Math.abs(rate - rest) > REST,
    update: (dt, moving) => {
      // Frozen, the glide comes to rest instead of rising on its own.
      rest = moving ? RISE : 0;
      const t = U.time.value;
      yaw.setFromAxisAngle(up, azimuth + Math.sin(t * 0.27) * 0.2);
      tilt.setFromAxisAngle(xAxis, TILT + Math.sin(t * 0.19) * 0.06);
      group.quaternion.copy(yaw).multiply(tilt);
      stepGlide(dt);
    },
  };
};

export default helix;
