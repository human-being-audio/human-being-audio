import type { FormBuilder } from "./index.ts";
import { resonantGlass } from "./resonance.ts";

const tide: FormBuilder = (kit) => {
  const { THREE, U, group } = kit;
  const add = resonantGlass(kit);
  for (let step = 0; step < 11; step += 1) {
    const arc = new THREE.TorusGeometry(
      0.44 + step * 0.105,
      0.045,
      10,
      72,
      Math.PI * 1.62
    );
    arc.rotateZ(0.21 * step);
    arc.rotateX(0.13 * step);
    arc.translate(0, 0, 0.08 * (step - 5));
    add(arc);
  }
  return () => {
    group.rotation.set(
      0.31 + 0.21 * Math.sin(U.time.value * 0.45),
      0.62 * Math.sin(U.time.value * 0.32),
      -0.23
    );
  };
};
export default tide;
