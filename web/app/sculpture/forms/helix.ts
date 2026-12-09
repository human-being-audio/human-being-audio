// Torus Glide: a (2,3) torus knot, the pitch that keeps rising, around a locked sub-anchor ring.

import type { FormBuilder } from "./index.ts";

const helix: FormBuilder = ({
  THREE,
  TSL,
  group,
  solid,
  wireOpacity,
  accent,
  helpers,
}) => {
  const { vec3 } = TSL;
  const { displace, printIn, filmThickness, glassMaterial, wireMaterial } =
    helpers;
  const cyan = vec3(0.28, 0.78, 0.96);
  // Nothing displaced: the helper still turns the normals with the drag's twist.
  const { position: pos, shaded } = displace(() => vec3(0));
  const mat = glassMaterial({
    color: 0xe6_f2_f8,
    metalness: 0.76,
    roughness: 0.12,
  });
  mat.positionNode = shaded;
  mat.iridescenceThicknessNode = filmThickness(260, 880);
  mat.emissiveNode = cyan
    .mul(0.1)
    .add(accent.mul(printIn(mat, solid).mul(1.6)));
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
  return (dt, moving) => {
    if (!moving) {
      return;
    }
    knotMesh.rotation.y += dt * 0.14;
    knotWire.rotation.y = knotMesh.rotation.y;
    knotMesh.rotation.x += dt * 0.05;
    knotWire.rotation.x = knotMesh.rotation.x;
  };
};

export default helix;
