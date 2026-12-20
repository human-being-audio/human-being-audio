import type { FormBuilder } from "./index.ts";
import { resonantGlass } from "./resonance.ts";

const clusters: FormBuilder = (kit) => {
  const { THREE, U, group } = kit;
  const add = resonantGlass(kit);
  for (let pad = 0; pad < 9; pad += 1) {
    const cell = new THREE.IcosahedronGeometry(0.43, 1);
    cell.translate(
      ((pad % 3) - 1) * 0.95,
      (Math.floor(pad / 3) - 1) * 0.95,
      0.34 * Math.cos(pad * 2.4)
    );
    add(cell);
  }
  return () => {
    group.rotation.set(
      0.31 + 0.21 * Math.sin(U.time.value * 0.45),
      0.62 * Math.sin(U.time.value * 0.32),
      -0.23
    );
  };
};
export default clusters;
