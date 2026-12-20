import type { FormBuilder } from "./index.ts";
import { resonantGlass } from "./resonance.ts";

const ribbons: FormBuilder = (kit) => {
  const { THREE, U, group } = kit;
  const add = resonantGlass(kit);
  for (let band = 1; band <= 3; band += 1) {
    const points = Array.from({ length: 161 }, (_, index) => {
      const t = index / 160;
      const turn = t * band * Math.PI * 2;
      return new THREE.Vector3(
        3 * t - 1.5,
        (band - 2) * 0.81 + 0.42 * Math.sin(turn),
        0.42 * Math.cos(turn)
      );
    });
    add(
      new THREE.TubeGeometry(new THREE.CatmullRomCurve3(points), 144, 0.125, 12)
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
export default ribbons;
