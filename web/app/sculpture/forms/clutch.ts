import type { FormBuilder } from "./index.ts";
import { resonantGlass } from "./resonance.ts";

const clutch: FormBuilder = (kit) => {
  const { THREE, U, group } = kit;
  const add = resonantGlass(kit);
  for (const side of [-1, 1]) {
    const profile = [
      [0.08, 0.74],
      [0.24, 0.7],
      [0.42, 0.49],
      [1.32, 0.23],
      [1.54, 0.19],
      [1.54, 0.12],
      [0.42, 0.4],
      [0.22, 0.61],
      [0.08, 0.65],
      [0.08, 0.74],
    ];
    const plate = new THREE.LatheGeometry(
      profile.map(([x, y]) => new THREE.Vector2(x, y)),
      96
    );
    plate.rotateX(side < 0 ? Math.PI : 0);
    add(plate);
  }
  add(new THREE.CylinderGeometry(0.069, 0.069, 2.36, 24));
  return () => {
    group.rotation.set(
      0.31 + 0.21 * Math.sin(U.time.value * 0.45),
      0.62 * Math.sin(U.time.value * 0.32),
      -0.23
    );
  };
};
export default clutch;
