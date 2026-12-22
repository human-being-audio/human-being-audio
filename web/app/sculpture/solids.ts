// The solids the forms are built from that three's own geometries don't cover: a box with rounded
// edges whose faces still have the vertices a shader needs to bend them (three's
// RoundedBoxGeometry leaves each face one quad), and the rod that helpers.strand bends along a
// curve, and a cut stone with rounded edges.

import type { mergeGeometries as MergeGeometries } from "three/addons/utils/BufferGeometryUtils.js";
import type { BufferGeometry, Vector3 } from "three/webgpu";

import type { ThreeWebGpuModule } from "./forms/index.ts";

export interface SlabOptions {
  // Quads along each side between the rounded edges.
  readonly segments?: readonly [number, number, number];
  readonly radius?: number;
  // Quads round each edge.
  readonly bevel?: number;
}

export interface StrandOptions {
  // How far the strand's curve gets from the form's centre: the shader draws it, so its vertices
  // can't tell the stage how much room it needs.
  readonly reach: number;
  readonly segments?: number;
  readonly sides?: number;
}

export type Corner = readonly [x: number, z: number];

export interface PrismOptions {
  readonly radius?: number;
  readonly bevel?: number;
  readonly rows?: number;
  readonly across?: number;
}

export interface Solids {
  readonly slab: (
    width: number,
    height: number,
    depth: number,
    options?: SlabOptions
  ) => BufferGeometry;
  readonly strand: (options: StrandOptions) => BufferGeometry;
  // A solid turned on a lathe from [radius, height] points running up its outside, every corner
  // of the profile cut with a small chamfer.
  readonly turned: (
    profile: readonly (readonly [number, number])[],
    options?: { readonly turns?: number; readonly chamfer?: number }
  ) => BufferGeometry;
  // An upright bar over a convex outline, given as [x, z] corners with the inside on the right
  // (polygon() makes a regular one), every edge rounded. `rows` quads run up its sides
  // and `across` along each: a shader that bends a flat side needs both, or its long triangles show.
  readonly prism: (
    corners: readonly Corner[],
    height: number,
    options?: PrismOptions
  ) => BufferGeometry;
  readonly polygon: (sides: number, reach: number) => Corner[];
  // One geometry from many, so they draw as one; the vertex attribute "part" says which each was.
  readonly merged: (parts: readonly BufferGeometry[]) => BufferGeometry;
  // An octahedron one unit from its centre to each point, its edges rounded.
  readonly gem: (radius?: number, detail?: number) => BufferGeometry;
}

// Where grid line i of a side sits, −half to half: the first and last `bevel` quads span the
// rounded edge, evenly in angle, and the rest the flat between them.
const gridLine = (
  i: number,
  flats: number,
  bevel: number,
  half: number,
  radius: number
): number => {
  const total = flats + bevel * 2;
  const flat = half - radius;
  if (i <= bevel) {
    return -flat - radius * Math.tan((1 - i / bevel) * (Math.PI / 4));
  }
  if (i >= total - bevel) {
    return flat + radius * Math.tan((1 - (total - i) / bevel) * (Math.PI / 4));
  }
  return -flat + ((i - bevel) / flats) * flat * 2;
};

// The nearest point to p of the octahedron |x| + |y| + |z| = size, for a p outside it: every
// coordinate gives up the same amount, and one that has less than that ends at 0.
const onOctahedron = (p: Vector3, size: number, out: Vector3): Vector3 => {
  const sorted = [Math.abs(p.x), Math.abs(p.y), Math.abs(p.z)].toSorted(
    (a, b) => b - a
  );
  let give = 0;
  let sum = 0;
  for (const [i, value] of sorted.entries()) {
    sum += value;
    const share = (sum - size) / (i + 1);
    give = value > share ? share : give;
  }
  const shrink = (value: number): number =>
    Math.sign(value) * Math.max(0, Math.abs(value) - give);
  return out.set(shrink(p.x), shrink(p.y), shrink(p.z));
};

export const createSolids = (
  THREE: ThreeWebGpuModule,
  mergeGeometries: typeof MergeGeometries
): Solids => ({
  gem: (radius = 0.05, detail = 7) => {
    const geometry = new THREE.OctahedronGeometry(1, detail);
    const position = geometry.getAttribute("position");
    const normal = geometry.getAttribute("normal");
    const point = new THREE.Vector3();
    const core = new THREE.Vector3();
    for (let v = 0; v < position.count; v += 1) {
      point.fromBufferAttribute(position, v);
      point.divideScalar(point.manhattanLength());
      onOctahedron(point, 1 - radius * Math.sqrt(3), core);
      point.sub(core).normalize();
      normal.setXYZ(v, point.x, point.y, point.z);
      point.multiplyScalar(radius).add(core);
      position.setXYZ(v, point.x, point.y, point.z);
    }
    return geometry;
  },
  merged: (parts) => {
    for (const [i, part] of parts.entries()) {
      const { count } = part.getAttribute("position");
      part.setAttribute(
        "part",
        new THREE.BufferAttribute(new Float32Array(count).fill(i), 1)
      );
    }
    const geometry = mergeGeometries([...parts]);
    for (const part of parts) {
      part.dispose();
    }
    return geometry;
  },
  polygon: (sides, reach) =>
    Array.from({ length: sides }, (_, i): Corner => {
      const angle = (i / sides) * Math.PI * 2;
      return [Math.sin(angle) * reach, Math.cos(angle) * reach];
    }),
  prism: (outline, height, options = {}) => {
    const { across = 1, bevel = 4, radius = 0.03, rows = 1 } = options;
    // Each corner of the outline pulled in by the radius, and the way its two sides face.
    const corners = outline.map(([x, z], i) => {
      const [bx, bz] = outline.at(i - 1) ?? [x, z];
      const [ax, az] = outline[(i + 1) % outline.length] ?? [x, z];
      const before = Math.atan2(bz - z, x - bx);
      const after = Math.atan2(z - az, ax - x);
      const turn = Math.atan2(
        Math.sin(after - before),
        Math.cos(after - before)
      );
      const middle = before + turn / 2;
      const inset = radius / Math.cos(turn / 2);
      return {
        from: before,
        turn,
        x: x - Math.sin(middle) * inset,
        z: z - Math.cos(middle) * inset,
      };
    });
    const middleX = corners.reduce((sum, { x }) => sum + x, 0) / corners.length;
    const middleZ = corners.reduce((sum, { z }) => sum + z, 0) / corners.length;
    // The rows from the middle of the bottom face to the middle of the top: how much of the
    // core outline they have, how far they stand off it, their height and how far they face up.
    const quarter = Array.from({ length: bevel + 1 }, (_, i) => {
      const lean = (i / bevel) * (Math.PI / 2);
      return { out: Math.sin(lean), up: Math.cos(lean) };
    });
    const straight = height / 2 - radius;
    const lines = [
      { out: 0, share: 0, up: -1, y: -height / 2 },
      ...quarter.map(({ out, up }) => ({
        out,
        share: 1,
        up: -up,
        y: -straight - radius * up,
      })),
      ...Array.from({ length: rows - 1 }, (_, i) => ({
        out: 1,
        share: 1,
        up: 0,
        y: straight * (((i + 1) / rows) * 2 - 1),
      })),
      ...quarter.toReversed().map(({ out, up }) => ({
        out,
        share: 1,
        up,
        y: straight + radius * up,
      })),
      { out: 0, share: 0, up: 1, y: height / 2 },
    ];
    // Once around the outline: each corner's turn, then the flat side to the next.
    const ring = corners.flatMap(({ from, turn, x, z }, i) => {
      const next = corners[(i + 1) % corners.length] ?? { x, z };
      return [
        ...Array.from({ length: bevel + 1 }, (_, k) => ({
          facing: from + (turn * k) / bevel,
          x,
          z,
        })),
        ...Array.from({ length: across - 1 }, (_, k) => {
          const along = (k + 1) / across;
          return {
            facing: from + turn,
            x: x + (next.x - x) * along,
            z: z + (next.z - z) * along,
          };
        }),
      ];
    });
    const columns = ring.length;
    const geometry = new THREE.PlaneGeometry(1, 1, columns, lines.length - 1);
    const position = geometry.getAttribute("position");
    const normal = geometry.getAttribute("normal");
    for (const [row, { out, share, up, y }] of lines.entries()) {
      for (let column = 0; column <= columns; column += 1) {
        const core = ring[column % columns];
        const x = Math.sin(core.facing) * out;
        const z = Math.cos(core.facing) * out;
        const v = row * (columns + 1) + column;
        position.setXYZ(
          v,
          middleX + (core.x - middleX) * share + x * radius,
          y,
          middleZ + (core.z - middleZ) * share + z * radius
        );
        normal.setXYZ(v, x, up, z);
      }
    }
    // The plane's rows run down where these run up.
    geometry.setIndex([...(geometry.getIndex()?.array ?? [])].toReversed());
    return geometry;
  },
  turned: (profile, options = {}) => {
    const { chamfer = 0.006, turns = 64 } = options;
    const corners = profile.map(([r, y]) => new THREE.Vector2(r, y));
    const points = corners.flatMap((corner, i) => {
      const before = corners[i - 1];
      const after = corners[i + 1];
      if (before === undefined || after === undefined) {
        return [corner];
      }
      return [before, after].map((other) =>
        corner
          .clone()
          .lerp(other, Math.min(0.4, chamfer / corner.distanceTo(other)))
      );
    });
    return new THREE.LatheGeometry(points, turns);
  },
  slab: (width, height, depth, options = {}) => {
    const { bevel = 3, segments = [1, 1, 1] } = options;
    const halves = [width / 2, height / 2, depth / 2];
    const radius = Math.min(options.radius ?? 0.02, ...halves);
    const counts = segments.map((n) => n + bevel * 2);
    const geometry = new THREE.BoxGeometry(2, 2, 2, ...counts);
    const position = geometry.getAttribute("position");
    const normal = geometry.getAttribute("normal");
    const point = new THREE.Vector3();
    const core = new THREE.Vector3();
    for (let v = 0; v < position.count; v += 1) {
      point.fromBufferAttribute(position, v);
      for (let axis = 0; axis < 3; axis += 1) {
        const line = Math.round(
          ((point.getComponent(axis) + 1) / 2) * counts[axis]
        );
        point.setComponent(
          axis,
          gridLine(line, segments[axis], bevel, halves[axis], radius)
        );
        core.setComponent(
          axis,
          THREE.MathUtils.clamp(
            point.getComponent(axis),
            radius - halves[axis],
            halves[axis] - radius
          )
        );
      }
      point.sub(core).normalize();
      normal.setXYZ(v, point.x, point.y, point.z);
      point.multiplyScalar(radius).add(core);
      position.setXYZ(v, point.x, point.y, point.z);
    }
    geometry.clearGroups();
    return geometry;
  },
  strand: ({ reach, segments = 128, sides = 12 }) => {
    const geometry = new THREE.CapsuleGeometry(1, 1, 4, sides, segments);
    geometry.boundingSphere = new THREE.Sphere(new THREE.Vector3(), reach);
    return geometry;
  },
});
