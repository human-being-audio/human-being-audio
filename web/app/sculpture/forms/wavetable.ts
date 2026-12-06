// Valence: a wavetable as a landscape. Across is one cycle of the wave, deep is the frame, and the
// table morphs sine → saw → square from front to back. Slice sets how many harmonics the band
// limit lets through, Formant shifts the morph, Open the amplitude; a playhead scans the frames on
// the bar.

import type { FormBuilder } from "./index.ts";

const wavetable: FormBuilder = ({
  THREE,
  TSL,
  U,
  group,
  solid,
  wireOpacity,
  accent,
  helpers,
}) => {
  const {
    Fn,
    Loop,
    float,
    vec3,
    mix,
    smoothstep,
    clamp,
    fract,
    sin,
    cos,
    abs,
    exp,
    pow,
    positionLocal,
    positionGeometry,
    PI,
    TWO_PI,
  } = TSL;
  const { deform, printIn, filmThickness, glassMaterial, wireMaterial } =
    helpers;
  const W = 2.6;
  const D = 1.9;
  const HARMONICS = 14;
  const violet = vec3(0.6, 0.36, 1);
  const cyan = vec3(0.22, 0.91, 1);
  const phase = positionGeometry.x.div(W).add(0.5);
  const frame = positionGeometry.z.div(D).add(0.5);

  const height = Fn(() => {
    const ph = phase.add(U.time.mul(0.06)).mul(TWO_PI);
    const saw = float(0).toVar();
    const square = float(0).toVar();
    const limit = mix(float(3), float(HARMONICS), U.slice);
    Loop(HARMONICS, ({ i }) => {
      const k = i.toFloat().add(1);
      // Each harmonic fades in as the band limit passes it, so the table never steps.
      const g = float(1)
        .sub(smoothstep(limit.sub(0.5), limit.add(0.5), k))
        .div(k);
      const s = sin(ph.mul(k)).mul(g);
      saw.addAssign(s);
      square.addAssign(s.mul(fract(k.mul(0.5)).mul(2)));
    });
    const m = clamp(frame.add(U.formant.sub(0.5).mul(0.7)), 0, 1);
    const sine = sin(ph);
    const w = mix(
      mix(sine, saw.mul(2 / Math.PI), smoothstep(0, 0.5, m)),
      square.mul(4 / Math.PI),
      smoothstep(0.5, 1, m)
    );
    const r = TSL.length(positionGeometry.xz);
    const ring = sin(r.mul(11).sub(U.hit.mul(12)))
      .mul(U.hit)
      .mul(0.09);
    return w.mul(mix(float(0.1), float(0.32), U.open)).add(ring);
  })();
  const pos = deform(positionLocal.add(vec3(0, height, 0)));

  const mat = glassMaterial({
    color: 0x9a_9c_c0,
    flatShading: true,
    roughness: 0.24,
    side: THREE.DoubleSide,
  });
  mat.positionNode = pos;
  mat.iridescenceThicknessNode = filmThickness(200, 900);
  const seam = printIn(mat, solid);
  const playhead = fract(U.bars.mul(0.25));
  const scan = exp(frame.sub(playhead).div(0.012).pow(2).negate());
  const frames = pow(abs(cos(frame.mul(PI.mul(24)))), float(90));
  mat.emissiveNode = mix(violet, cyan, frame)
    .mul(scan.mul(2.4).add(frames.mul(0.9)).add(0.02))
    .add(accent.mul(seam.mul(1.6)))
    .add(cyan.mul(U.hit.mul(0.4)));
  const surface = new THREE.Mesh(
    new THREE.PlaneGeometry(W, D, 320, 64).rotateX(-Math.PI / 2),
    mat
  );
  const wire = new THREE.Mesh(
    new THREE.PlaneGeometry(W, D, 64, 16).rotateX(-Math.PI / 2),
    wireMaterial(violet, wireOpacity)
  );
  wire.material.positionNode = pos;
  surface.frustumCulled = false;
  wire.frustumCulled = false;
  group.add(surface, wire);
  group.rotation.set(0.62, -0.42, 0);
  group.scale.setScalar(0.94);
};

export default wavetable;
