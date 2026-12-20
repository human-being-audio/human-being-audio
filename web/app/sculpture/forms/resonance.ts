import type { BufferGeometry } from "three/webgpu";

import type { FormKit } from "./index.ts";

export const resonantGlass = ({
  THREE,
  TSL,
  helpers,
  accent,
  wireOpacity,
  group,
  U,
  solid,
}: FormKit) => {
  const glass = helpers.glassMaterial({ roughness: 0.17 });
  const outline = helpers.wireMaterial(accent, wireOpacity);
  const p = TSL.positionLocal;
  const beat = U.hit.mul(0.065).add(U.open.mul(0.08));
  const ripple = TSL.sin(p.x.mul(4).add(U.time.mul(2))).mul(beat);
  const position = helpers.deform(p.mul(ripple.add(1)));
  glass.positionNode = position;
  outline.positionNode = position;
  glass.iridescenceThicknessNode = helpers.filmThickness(240, 830);
  glass.emissiveNode = accent.mul(
    helpers.printIn(glass, solid).mul(1.6).add(0.11)
  );
  return (shape: BufferGeometry) => {
    group.add(new THREE.Mesh(shape, glass), new THREE.Mesh(shape, outline));
  };
};
