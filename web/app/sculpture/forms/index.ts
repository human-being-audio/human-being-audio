// One sculpture per plug-in (lib/catalog.ts `form`). Each module's default export builds its form
// into `kit.group` and may return update(dt, moving), called every frame the form is on screen, or
// a FormPlay when it plays its own gesture (../gestures.ts).
//
// kit: { THREE, TSL, U, stage, hand, id, group, solid, wire, wireOpacity, accent, helpers, addons }
//   U        shared uniforms: time, bars (the plug-in's tempo), slice, formant, open, chaos (the
//            console's macros, 0–1), twist, squash (drag springs), hit, swell, seed
//   hand     the pointer on the grab zone (StageHand); the twist and squash springs stay at rest
//            for a form that plays its own gesture
//   id       the form's own id, to tell its own presses (hand.form) from the next form's while it
//            fades out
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
  Vector3,
} from "three/webgpu";

import caliper from "./caliper.ts";
import chladni from "./chladni.ts";
import clusters from "./clusters.ts";
import clutch from "./clutch.ts";
import dipole from "./dipole.ts";
import fold from "./fold.ts";
import geodesic from "./geodesic.ts";
import helix from "./helix.ts";
import horizon from "./horizon.ts";
import iris from "./iris.ts";
import lattice from "./lattice.ts";
import membrane from "./membrane.ts";
import monoliths from "./monoliths.ts";
import octahedron from "./octahedron.ts";
import panels from "./panels.ts";
import pendulum from "./pendulum.ts";
import piston from "./piston.ts";
import prisms from "./prisms.ts";
import ribbons from "./ribbons.ts";
import rings from "./rings.ts";
import roll from "./roll.ts";
import spools from "./spools.ts";
import strata from "./strata.ts";
import tide from "./tide.ts";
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

// The hand on the grab zone as the form on show reads it each frame it draws.
export interface StageHand {
  // A pointer is pressed on the grab zone.
  readonly down: boolean;
  // The form on show when the press began: a form answers only presses made on it (FormKit.id),
  // not one made on the form before or after it in the reel.
  readonly form: string | null;
  // The press is a finger, whose vertical drags scroll the page instead of reaching the form.
  readonly touch: boolean;
  // Where the pointer meets the plane through the stage's centre facing the camera (world units),
  // and how fast it moves there (world units a second, smoothed). Both hold still once it lets go,
  // so the frame that sees the release reads the flick.
  readonly point: Vector3;
  readonly velocity: Vector3;
  // The way from the stage's centre to the camera (a unit vector), that plane's normal.
  readonly eye: Vector3;
  // How far the press has dragged on screen, in sculpture radii (half the shot's size), y up.
  readonly dragX: number;
  readonly dragY: number;
  // Seconds the press has lasted.
  readonly held: number;
  // Counts that only rise, so a form tells a new one from the last it saw: presses, presses let go
  // (a tap is one), and taps (let go within 6 px and 400 ms). A press the page takes over for a
  // scroll ends without a release.
  readonly presses: number;
  readonly releases: number;
  readonly taps: number;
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
  readonly hand: StageHand;
  readonly id: string;
  readonly group: Group;
  readonly solid: UniformNode<"float">;
  readonly wire: UniformNode<"float">;
  readonly wireOpacity: Node<"float">;
  readonly accent: UniformNode<"color">;
  readonly addons: StageAddons;
  readonly helpers: StageHelpers;
}

export type FormUpdate = (dt: number, moving: boolean) => void;
// A form that plays its own gesture: update, and whether what the hand set off still moves, so
// the stage keeps drawing until it comes to rest.
export interface FormPlay {
  readonly update: FormUpdate;
  readonly busy: () => boolean;
}
export type FormBuilder = (kit: FormKit) => FormPlay | FormUpdate | undefined;

export const FORM_BUILDERS: Record<string, FormBuilder> = {
  caliper,
  chladni,
  dipole,
  geodesic,
  helix,
  horizon,
  ribbons,
  tide,
  fold,
  clutch,
  clusters,
  iris,
  lattice,
  pendulum,
  membrane,
  monoliths,
  octahedron,
  panels,
  piston,
  prisms,
  rings,
  roll,
  spools,
  strata,
  triad,
  tube,
  voronoi,
  vortex,
  wavetable,
};
