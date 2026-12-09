// Cutline: a vowel-rippled tube around a ring that never moves. Formant moves the ripple's lobes
// between front and back vowels, Open deepens them, Slice adds the fine step ripple.

import type { Node } from "three/webgpu";

import type { FormBuilder } from "./index.ts";

const tube: FormBuilder = ({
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
    float,
    vec3,
    mix,
    smoothstep,
    floor,
    fract,
    sin,
    atan,
    mx_noise_float,
    positionGeometry,
  } = TSL;
  const { displace, printIn, filmThickness, glassMaterial, wireMaterial } =
    helpers;
  const amber = vec3(0.96, 0.62, 0.2);
  const FRONT = [1.1, 9.2, 12, 14, 18] as const;
  const BACK = [1.3, 3.2, 9.4, 13, 18] as const;
  const AMP = [0.075, 0.055, 0.04, 0.03, 0.022] as const;
  const MAJOR = 1.02;
  const rippleAt = Fn(([p]: [Node<"vec3">]) => {
    const u = atan(p.y, p.x);
    let r: Node<"float"> = float(0);
    for (let j = 0; j < 5; j += 1) {
      const kf = mix(float(FRONT[j]), float(BACK[j]), U.formant);
      const k0 = floor(kf);
      const w = fract(kf);
      const ph = U.time.mul(0.45 + j * 0.25);
      r = r.add(
        mix(sin(u.mul(k0).add(ph)), sin(u.mul(k0.add(1)).add(ph)), w).mul(
          AMP[j]
        )
      );
    }
    r = r.mul(mix(float(0.55), float(1.7), U.open));
    r = r.add(
      sin(u.mul(floor(mix(float(16), float(40), U.slice))).sub(U.time.mul(1.2)))
        .mul(0.018)
        .mul(U.slice.add(0.2))
    );
    r = r.add(
      mx_noise_float(
        p.mul(2.2).add(vec3(U.seed.mul(9), 0, U.time.mul(0.5)))
      ).mul(U.chaos.mul(0.17))
    );
    return r.mul(float(1).add(U.hit.mul(0.9)));
  });
  const ripple = rippleAt(positionGeometry);
  // The ripple pushes along the torus's own normal, away from the ring through its tube.
  const { position, shaded } = displace((p) =>
    TSL.normalize(p.sub(vec3(TSL.normalize(p.xy).mul(MAJOR), 0))).mul(
      rippleAt(p)
    )
  );
  const mat = glassMaterial({
    color: 0xf3_e9_dc,
    metalness: 0.72,
    roughness: 0.15,
  });
  mat.positionNode = shaded;
  mat.iridescenceThicknessNode = filmThickness(300, 860);
  const seam = printIn(mat, solid);
  mat.emissiveNode = amber
    .mul(smoothstep(0.07, 0.18, ripple).mul(0.55))
    .add(accent.mul(seam.mul(1.6)));
  const body = new THREE.Mesh(
    new THREE.TorusGeometry(MAJOR, 0.24, 40, 320),
    mat
  );
  const bodyWire = new THREE.Mesh(
    new THREE.TorusGeometry(MAJOR, 0.24, 12, 96),
    wireMaterial(amber, wireOpacity)
  );
  bodyWire.material.positionNode = position;

  const subMat = new THREE.MeshStandardNodeMaterial({
    color: 0x0a_0d_12,
    metalness: 0.4,
    roughness: 0.35,
  });
  const subSeam = printIn(subMat, solid);
  subMat.emissiveNode = accent.mul(float(0.9).add(subSeam));
  const sub = new THREE.Mesh(
    new THREE.TorusGeometry(0.5, 0.032, 12, 192),
    subMat
  );
  group.add(body, bodyWire, sub);
  group.rotation.x = -1.05;
  return (dt, moving) => {
    if (moving) {
      body.rotation.z += dt * 0.1;
      bodyWire.rotation.z = body.rotation.z;
    }
  };
};

export default tube;
