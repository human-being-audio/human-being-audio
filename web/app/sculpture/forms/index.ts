// One sculpture per plug-in (lib/catalog.ts `form`). Each module's default export builds its form
// into `kit.group` and may return update(dt, moving), called every frame the form is on screen.
//
// kit: { THREE, TSL, U, stage, group, solid, wire, wireOpacity, accent, helpers, addons }
//   U        shared uniforms: time, bars (the plug-in's tempo), slice, formant, open, chaos (the
//            console's macros, 0–1), twist, squash (drag springs), hit, swell, seed
//   solid    0 → 1 while the form prints in; wire is its blueprint, shown first
//   accent   the plug-in's colour, linear sRGB
//   helpers  deform(p) (twist and squash), displace(field) → a displaced surface's position and
//            its position with its true normal (for smooth shading without flatShading),
//            printIn(material, solid) → seam glow, glassMaterial(),
//            wireMaterial(glow, opacity), filmThickness(lo, hi), spectrum(t), fresnel(), seedInt
//   addons   three's example geometries the forms use (RoundedBoxGeometry)
// Forms import nothing at runtime (three arrives in the kit), so Node tests can load this registry.

import type { RoundedBoxGeometry } from "three/addons/geometries/RoundedBoxGeometry.js";
import type * as TslModule from "three/tsl";
import type * as ThreeWebGpu from "three/webgpu";
import type {
  Group,
  MeshPhysicalNodeMaterial,
  MeshPhysicalNodeMaterialParameters,
  MeshStandardNodeMaterial,
  Node,
  NodeMaterial,
  UniformNode,
} from "three/webgpu";

import caliper from "./caliper.ts";
import chladni from "./chladni.ts";
import dipole from "./dipole.ts";
import geodesic from "./geodesic.ts";
import helix from "./helix.ts";
import horizon from "./horizon.ts";
import iris from "./iris.ts";
import knot from "./knot.ts";
import lattice from "./lattice.ts";
import membrane from "./membrane.ts";
import monoliths from "./monoliths.ts";
import octahedron from "./octahedron.ts";
import panels from "./panels.ts";
import pendulum from "./pendulum.ts";
import piston from "./piston.ts";
import prisms from "./prisms.ts";
import rings from "./rings.ts";
import spools from "./spools.ts";
import strata from "./strata.ts";
import triad from "./triad.ts";
import tube from "./tube.ts";
import voronoi from "./voronoi.ts";
import vortex from "./vortex.ts";
import wavetable from "./wavetable.ts";

export type ThreeWebGpuModule = typeof ThreeWebGpu;
export type ThreeTslModule = typeof TslModule;
export type RoundedBoxGeometryCtor = typeof RoundedBoxGeometry;

export type MacroName = "chaos" | "formant" | "open" | "slice";
export type StageMacros = Record<MacroName, number>;

export interface SculptureStageState {
  form: string | null;
  pluginId: string | null;
  hue: number;
  bpm: number;
  seed: number;
  macros: StageMacros;
  autoShowcase: boolean;
  frozen: boolean;
  hit: number;
  wake: () => void;
}

export interface StageUniforms {
  readonly time: UniformNode<"float">;
  readonly bars: UniformNode<"float">;
  readonly slice: UniformNode<"float">;
  readonly formant: UniformNode<"float">;
  readonly open: UniformNode<"float">;
  readonly chaos: UniformNode<"float">;
  readonly twist: UniformNode<"float">;
  readonly squash: UniformNode<"float">;
  readonly hit: UniformNode<"float">;
  readonly swell: UniformNode<"float">;
  readonly seed: UniformNode<"float">;
}

export interface StageHelpers {
  readonly spectrum: (t: Node<"float">) => Node<"vec3">;
  readonly fresnel: () => Node<"float">;
  readonly seedInt: Node<"float">;
  readonly deform: (p: Node<"vec3">) => Node<"vec3">;
  readonly displace: (
    field: (p: Node<"vec3">, n: Node<"vec3">) => Node<"vec3">
  ) => { readonly position: Node<"vec3">; readonly shaded: Node<"vec3"> };
  readonly printIn: (
    material: NodeMaterial,
    presence: Node<"float">
  ) => Node<"float">;
  readonly filmThickness: (lo: number, hi: number) => Node<"float">;
  readonly glassMaterial: (
    opts?: MeshPhysicalNodeMaterialParameters
  ) => MeshPhysicalNodeMaterial;
  readonly wireMaterial: (
    glow: Node<"color"> | Node<"vec3">,
    opacity: Node<"float">
  ) => MeshStandardNodeMaterial;
}

export interface StageAddons {
  readonly RoundedBoxGeometry: RoundedBoxGeometryCtor;
}

export interface FormKit {
  readonly THREE: ThreeWebGpuModule;
  readonly TSL: ThreeTslModule;
  readonly U: StageUniforms;
  readonly stage: SculptureStageState;
  readonly group: Group;
  readonly solid: UniformNode<"float">;
  readonly wire: UniformNode<"float">;
  readonly wireOpacity: Node<"float">;
  readonly accent: UniformNode<"color">;
  readonly addons: StageAddons;
  readonly helpers: StageHelpers;
}

export type FormUpdate = (dt: number, moving: boolean) => void;
export type FormBuilder = (kit: FormKit) => FormUpdate | undefined;

export const FORM_BUILDERS: Record<string, FormBuilder> = {
  caliper,
  chladni,
  dipole,
  geodesic,
  helix,
  horizon,
  iris,
  knot,
  lattice,
  pendulum,
  membrane,
  monoliths,
  octahedron,
  panels,
  piston,
  prisms,
  rings,
  spools,
  strata,
  triad,
  tube,
  voronoi,
  vortex,
  wavetable,
};
