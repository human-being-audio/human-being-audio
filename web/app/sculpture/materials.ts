// What the forms are made of: the shader helpers and materials they share (FormKit.helpers), and
// the skins the stage puts on a finished form while it prints in.

import type {
  Group,
  Mesh,
  Node,
  NodeMaterial,
  Object3D,
  UniformNode,
} from "three/webgpu";

import type {
  StageHelpers,
  StageUniforms,
  ThreeTslModule,
  ThreeWebGpuModule,
} from "./forms/index.ts";

// The finite-difference step for displaced normals (world units): far below any ripple's
// wavelength, far above float precision at the stage's scale.
const DISPLACE_STEP = 1e-3;
// The same along a strand, as a share of its length.
const STRAND_STEP = 2e-3;
// The smallest square of the blueprint, in device pixels.
const BLUEPRINT_CELL = 22;
// What the crown's shadow camera sees. Three swaps an ordinary mesh's material for its own in a
// shadow pass and builds that pipeline as it draws, which stalls the first frame of every form;
// a caster on a layer of its own wears a plain material the stage compiles ahead like any other.
export const CASTER_LAYER = 1;

export const createCasterMaterial = (
  THREE: ThreeWebGpuModule,
  TSL: ThreeTslModule,
  { positionNode, side }: NodeMaterial
): NodeMaterial => {
  const caster = new THREE.NodeMaterial();
  caster.allowOverride = false;
  // Only its depth is kept.
  caster.fragmentNode = TSL.vec4(0, 0, 0, 1);
  caster.positionNode = positionNode;
  caster.side = side;
  return caster;
};

export const createStageHelpers = (
  THREE: ThreeWebGpuModule,
  TSL: ThreeTslModule,
  U: StageUniforms
): StageHelpers => {
  const {
    Fn,
    float,
    vec3,
    cos,
    abs,
    clamp,
    pow,
    dot,
    floor,
    mx_noise_float,
    rotate,
    select,
    cross,
    normalize,
    positionLocal,
    normalGeometry,
    normalLocal,
    positionGeometry,
    positionWorld,
    normalView,
    positionViewDirection,
    vertexStage,
    TWO_PI,
  } = TSL;

  const strandAt = positionGeometry.y.add(0.5).clamp(0, 1);
  const spectrum = Fn(([t]: [Node<"float">]) =>
    vec3(0.5).add(
      vec3(0.5).mul(cos(TWO_PI.mul(vec3(t).add(vec3(0, 0.33, 0.67)))))
    )
  );
  const fresnel = Fn(() =>
    pow(float(1).sub(abs(dot(normalView, positionViewDirection))), 3)
  );
  const deform = Fn(([p]: [Node<"vec3">]) => {
    const q = rotate(p, vec3(0, U.twist.mul(p.y), 0));
    return q.mul(
      vec3(
        float(1).sub(U.squash.mul(0.45)),
        float(1).add(U.squash),
        float(1).sub(U.squash.mul(0.45))
      )
    );
  });

  // A displaced surface, p + field(p, n) bent by the drag, with its true normal: its tangents go
  // through the same map by finite differences (as three's webgpu_tsl_raging_sea does for its
  // waves) and the result is written to normalLocal in the vertex stage, the way three's own
  // instancing does. It shades smooth at any tessellation where flat shading would facet it, and
  // the light stays on the surface through a twist.
  const displace: StageHelpers["displace"] = (field) => {
    const surface = (p: Node<"vec3">, n: Node<"vec3">): Node<"vec3"> =>
      deform(p.add(field(p, n)));
    return Fn(() => {
      const p = positionLocal.toVar();
      const n = normalLocal.toVar();
      const t = normalize(
        cross(
          n,
          select(abs(n.y).greaterThan(0.9), vec3(1, 0, 0), vec3(0, 1, 0))
        )
      ).toVar();
      const b = cross(n, t).toVar();
      const at = surface(p, n).toVar();
      const du = surface(p.add(t.mul(DISPLACE_STEP)), n).sub(at);
      const dv = surface(p.add(b.mul(DISPLACE_STEP)), n).sub(at);
      normalLocal.assign(normalize(cross(du, dv)));
      return at;
    })();
  };

  // A rod (solids.strand) laid along a curve: its height is the way along (0 to 1), its normal the
  // way out from it, and the frame comes from the curve's own tangent, so any curve a shader can
  // write is a round tube with round ends and true normals. `across` is a direction the curve never
  // runs along.
  const strand: StageHelpers["strand"] = (curve, radius, across) =>
    Fn(() => {
      const t = strandAt;
      const at = curve(t).toVar();
      const tangent = normalize(
        curve(t.add(STRAND_STEP)).sub(curve(t.sub(STRAND_STEP)))
      ).toVar();
      const side = normalize(cross(vec3(...across), tangent)).toVar();
      const out = side
        .mul(normalGeometry.x)
        .add(tangent.mul(normalGeometry.y))
        .add(cross(side, tangent).mul(normalGeometry.z))
        .toVar();
      normalLocal.assign(out);
      return deform(at.add(out.mul(radius(t))));
    })();

  // The film's thickness drifts over half a unit or more, far wider than any form's triangles, so
  // the vertices carry it instead of every pixel evaluating the noise.
  const filmThickness = (lo: number, hi: number): Node<"float"> =>
    vertexStage(
      TSL.mix(
        float(lo),
        float(hi),
        clamp(
          U.formant
            .mul(0.65)
            .add(mx_noise_float(positionWorld.mul(1.4)).mul(0.35).add(0.2)),
          0,
          1
        )
      )
    );

  const glassMaterial: StageHelpers["glassMaterial"] = ({
    film: [thin, thick] = [240, 830],
    ...opts
  } = {}) => {
    const material = new THREE.MeshPhysicalNodeMaterial({
      clearcoat: 1,
      clearcoatRoughness: 0.06,
      color: 0xe8_e6_f4,
      iridescence: 0.85,
      iridescenceIOR: 1.6,
      metalness: 0.9,
      roughness: 0.14,
      ...opts,
    });
    if (material.iridescence > 0) {
      material.iridescenceThicknessNode = filmThickness(thin, thick);
    }
    return material;
  };

  // A frosted tube with a light in it: brightest where it faces the eye and falling off round its
  // sides, where the studio reflects, so a lit rod or ring stays round.
  const facing = dot(normalView, positionViewDirection).max(0);
  const lightPipe: StageHelpers["lightPipe"] = (light, opts) => {
    const material = new THREE.MeshPhysicalNodeMaterial({
      clearcoat: 1,
      clearcoatRoughness: 0.1,
      color: 0x6e_6e_80,
      metalness: 0.2,
      roughness: 0.32,
      ...opts,
    });
    material.positionNode = deform(positionLocal);
    material.emissiveNode = light.mul(facing.mul(facing).mul(0.95).add(0.12));
    return material;
  };

  return {
    deform,
    displace,
    fresnel,
    glassMaterial,
    lightPipe,
    seedInt: floor(U.seed.mul(4096)),
    spectrum,
    strand,
    strandAt,
  };
};

// three types a material's node slots, and a shadow, without the value they hold.
export const isScalar = (node: Node | null): node is Node<"float"> =>
  node !== null;
const isColour = (node: Node | null): node is Node<"vec3"> => node !== null;

// What a form wears: its own materials once it stands, and until then the ones that print it in.
export type SkinName = "printing" | "settled";

export interface Skins {
  // The skins the renderer has compiled, so the stage never stalls a frame on one that isn't.
  readonly ready: Set<SkinName>;
  // Returns what it wore before.
  readonly wear: (skin: SkinName) => SkinName;
  // Whether the form throws a shadow.
  readonly cast: (on: boolean) => void;
  readonly dispose: () => void;
}

export interface SkinUniforms {
  // 0 → 1 as the form prints in; the blueprint is shown first.
  readonly solid: UniformNode<"float">;
  readonly wire: UniformNode<"float">;
  readonly accent: UniformNode<"color">;
  // How much of the sky a point sees: a solid surface's ambient occlusion.
  readonly openness: Node<"float">;
}

// A form is built as it stands, and the stage prints it: every mesh gets a second material that
// cuts it from the floor up as `solid` goes 0 → 1, with a thin bright seam where it is being made,
// and a blueprint of its surface that shows until it is. Alpha to coverage turns the cut into
// MSAA-smoothed coverage instead of a ragged alpha-test edge. The cut discards, which costs the
// GPU its hidden-surface removal (every overlapped surface is shaded in full), so a form that
// stands wears its own material again.
export const createSkins = (
  THREE: ThreeWebGpuModule,
  TSL: ThreeTslModule,
  group: Group,
  { solid, wire, accent, openness }: SkinUniforms
): Skins => {
  const { exp, float, materialOpacity, positionWorld, smoothstep, uv } = TSL;
  const height = positionWorld.y.mul(0.31).add(0.5);
  const grain = TSL.mx_noise_float(positionWorld.mul(3.2)).mul(0.035);
  const cut = height.add(grain).sub(solid.mul(1.32).sub(0.16));
  const seam = accent.mul(exp(cut.div(0.022).pow(2).negate()).mul(1.6));

  const printed = (material: NodeMaterial): NodeMaterial => {
    const printing = material.clone();
    if (material.transparent) {
      const { opacityNode } = material;
      printing.opacityNode = (
        isScalar(opacityNode) ? opacityNode : materialOpacity
      ).mul(solid);
      return printing;
    }
    printing.opacityNode = float(1).sub(smoothstep(-0.006, 0.006, cut));
    printing.alphaTest = 0.5;
    printing.alphaToCoverage = true;
    if (printing instanceof THREE.MeshStandardNodeMaterial) {
      const { emissiveNode } = printing;
      printing.emissiveNode = isColour(emissiveNode)
        ? TSL.vec3(emissiveNode).add(seam)
        : seam;
    }
    return printing;
  };

  // The blueprint rules each surface along its uv, halving the squares until they are as small as
  // BLUEPRINT_CELL allows, so a bead and a slab are drawn at the same density.
  const step = TSL.fwidth(uv());
  const cells = uv().mul(
    TSL.exp2(step.mul(BLUEPRINT_CELL).log2().negate().floor().clamp(0, 6))
  );
  const line = float(1).sub(
    smoothstep(
      0.4,
      1.4,
      float(0.5).sub(cells.fract().sub(0.5).abs()).div(TSL.fwidth(cells))
    )
  );
  const drawn = line.x.max(line.y).mul(wire).mul(solid.oneMinus());
  const blueprintOf = (material: NodeMaterial): NodeMaterial => {
    // Lines of one colour look the same in either order, so three needn't draw back, then front.
    const blueprint = new THREE.MeshBasicNodeMaterial({
      depthWrite: false,
      forceSinglePass: true,
      side: THREE.DoubleSide,
      transparent: true,
    });
    blueprint.colorNode = accent;
    blueprint.opacityNode = drawn.mul(0.9);
    blueprint.positionNode = material.positionNode;
    return blueprint;
  };

  // The blueprint and the caster of a mesh follow it; glass has neither.
  interface Made {
    readonly settled: NodeMaterial;
    readonly printing: NodeMaterial;
    readonly opaque: {
      readonly blueprint: NodeMaterial;
      readonly caster: NodeMaterial;
    } | null;
  }
  const materials = new Map<NodeMaterial, Made>();
  const dress = (settled: NodeMaterial): Made => {
    if (!settled.transparent) {
      settled.aoNode = openness;
    }
    const made = materials.get(settled) ?? {
      printing: printed(settled),
      settled,
      opaque: settled.transparent
        ? null
        : {
            blueprint: blueprintOf(settled),
            caster: createCasterMaterial(THREE, TSL, settled),
          },
    };
    materials.set(settled, made);
    return made;
  };
  const isMesh = (object: Object3D): object is Mesh =>
    object instanceof THREE.Mesh;
  const dressed: { readonly mesh: Mesh; readonly made: Made }[] = [];
  group.traverse((object) => {
    if (isMesh(object) && object.material instanceof THREE.NodeMaterial) {
      dressed.push({ made: dress(object.material), mesh: object });
    }
  });
  // A clone shares the geometry and an InstancedMesh's copies of it keep their own matrices, so
  // the follower takes the form's, which its update may move.
  const follow = (mesh: Mesh, material: NodeMaterial): Mesh => {
    const follower = mesh.clone(false);
    follower.material = material;
    follower.position.set(0, 0, 0);
    follower.quaternion.identity();
    follower.scale.set(1, 1, 1);
    follower.visible = true;
    if (
      follower instanceof THREE.InstancedMesh &&
      mesh instanceof THREE.InstancedMesh
    ) {
      follower.instanceMatrix = mesh.instanceMatrix;
    }
    mesh.add(follower);
    return follower;
  };
  const outlines: Mesh[] = [];
  const casters: Mesh[] = [];
  for (const { mesh, made } of dressed) {
    // The canvas is fitted to the form, so nothing of it is ever out of view.
    mesh.frustumCulled = false;
    if (made.opaque !== null) {
      outlines.push(follow(mesh, made.opaque.blueprint));
      const caster = follow(mesh, made.opaque.caster);
      caster.castShadow = true;
      caster.layers.set(CASTER_LAYER);
      casters.push(caster);
      mesh.receiveShadow = true;
    }
  }

  let worn: SkinName = "settled";
  const wear = (skin: SkinName): SkinName => {
    const before = worn;
    if (skin !== before) {
      worn = skin;
      for (const { made, mesh } of dressed) {
        mesh.material = made[skin];
      }
      for (const outline of outlines) {
        outline.visible = skin === "printing";
      }
    }
    return before;
  };
  wear("printing");

  return {
    cast: (on) => {
      for (const caster of casters) {
        caster.visible = on;
      }
    },
    dispose: () => {
      for (const { opaque, printing, settled } of materials.values()) {
        settled.dispose();
        printing.dispose();
        opaque?.blueprint.dispose();
        opaque?.caster.dispose();
      }
      for (const { mesh } of dressed) {
        mesh.geometry.dispose();
      }
    },
    ready: new Set(),
    wear,
  };
};
