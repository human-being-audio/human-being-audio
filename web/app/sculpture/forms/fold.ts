import type { FormBuilder } from "./index.ts";
import { resonantGlass } from "./resonance.ts";

const fold: FormBuilder = (kit) => {
  const { THREE, U, group } = kit;
  const add = resonantGlass(kit);
  for (let layer = -4; layer <= 4; layer += 1) {
    const path = Array.from({ length: 81 }, (_, index) => {
      const t = index / 80;
      const phase = t * Math.PI * 4 + 0.21 * layer;
      return new THREE.Vector3(
        3 * t - 1.5,
        0.88 * Math.asin(Math.sin(phase)) * 0.78,
        0.2 * layer
      );
    });
    add(
      new THREE.TubeGeometry(new THREE.CatmullRomCurve3(path), 120, 0.055, 10)
    );
  }
  return () => {
    group.rotation.set(
      0.31 + 0.21 * Math.sin(U.time.value * 0.45),
      0.62 * Math.sin(U.time.value * 0.32),
      -0.23
    );
  };
};
export default fold;
