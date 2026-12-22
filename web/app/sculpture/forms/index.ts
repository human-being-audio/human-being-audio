// One sculpture per plug-in (lib/catalog.ts `form`). Each module's default export builds its form,
// finished, into `kit.group` and may return update(dt, moving), called every frame the form is on
// screen, or a FormPlay when it plays its own gesture (../gestures.ts). The stage prints it in and
// out (../materials.ts), so a form never handles its own arrival.
//
// kit: { THREE, TSL, U, stage, hand, id, group, accent, helpers, solids }
//   U        shared uniforms: time, bars (the plug-in's tempo), slice, formant, open, chaos (the
//            console's macros, 0–1), twist, squash (drag springs), hit, swell, seed
//   hand     the pointer on the grab zone (StageHand); the twist and squash springs stay at rest
//            for a form that plays its own gesture
//   id       the form's own id, to tell its own presses (hand.form) from the next form's while it
//            fades out
//   accent   the plug-in's colour, linear sRGB
//   helpers  deform(p) (twist and squash), displace(field) → a displaced surface with its true
//            normal, strand(curve, radius, across) → a round tube along a curve, glassMaterial(),
//            lightPipe(light), spectrum(t), fresnel(), seedInt
//   solids   slab() (a box with rounded edges), prism() (a rounded n-sided
//            bar), turned() (lathe work), gem() (a cut octahedron) and strand() (the rod
//            helpers.strand bends)
// Forms import nothing at runtime (three arrives in the kit), and each is its own chunk: a page
// loads the sculptures it shows.

import type * as TslModule from "three/tsl";
import type * as ThreeWebGpu from "three/webgpu";
import type {
  Group,
  MeshPhysicalNodeMaterial,
  MeshPhysicalNodeMaterialParameters,
  Node,
  UniformNode,
  Vector3,
} from "three/webgpu";

import type { Solids } from "../solids.ts";

export type ThreeWebGpuModule = typeof ThreeWebGpu;
export type ThreeTslModule = typeof TslModule;

export type MacroName = "chaos" | "formant" | "open" | "slice";
export type StageMacros = Record<MacroName, number>;

export interface SculptureStageState {
  form: string | null;
  // The form the page will ask for next, loaded ahead while this one is on show.
  next: string | null;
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
  ) => Node<"vec3">;
  readonly strand: (
    curve: (t: Node<"float">) => Node<"vec3">,
    radius: (t: Node<"float">) => Node<"float">,
    across: readonly [number, number, number]
  ) => Node<"vec3">;
  // How far along its strand a point is, 0 to 1.
  readonly strandAt: Node<"float">;
  readonly glassMaterial: (opts?: GlassOptions) => MeshPhysicalNodeMaterial;
  // A frosted tube lit from inside by `light`, already bent by deform().
  readonly lightPipe: (
    light: Node<"vec3"> | Node<"color" | "vec3">,
    opts?: MeshPhysicalNodeMaterialParameters
  ) => MeshPhysicalNodeMaterial;
}

export interface GlassOptions extends MeshPhysicalNodeMaterialParameters {
  // The thin film's thickness range in nanometres, where it has one (iridescence).
  readonly film?: readonly [number, number];
}

export interface FormKit {
  readonly THREE: ThreeWebGpuModule;
  readonly TSL: ThreeTslModule;
  readonly U: StageUniforms;
  readonly stage: SculptureStageState;
  readonly hand: StageHand;
  readonly id: string;
  readonly group: Group;
  readonly accent: UniformNode<"color">;
  readonly solids: Solids;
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

export type FormLoader = () => Promise<{ readonly default: FormBuilder }>;

export const FORM_BUILDERS: Readonly<Record<string, FormLoader>> = {
  caliper: async () => await import("./caliper.ts"),
  chladni: async () => await import("./chladni.ts"),
  clusters: async () => await import("./clusters.ts"),
  clutch: async () => await import("./clutch.ts"),
  dipole: async () => await import("./dipole.ts"),
  fold: async () => await import("./fold.ts"),
  geodesic: async () => await import("./geodesic.ts"),
  helix: async () => await import("./helix.ts"),
  horizon: async () => await import("./horizon.ts"),
  iris: async () => await import("./iris.ts"),
  lattice: async () => await import("./lattice.ts"),
  membrane: async () => await import("./membrane.ts"),
  monoliths: async () => await import("./monoliths.ts"),
  octahedron: async () => await import("./octahedron.ts"),
  panels: async () => await import("./panels.ts"),
  pendulum: async () => await import("./pendulum.ts"),
  piston: async () => await import("./piston.ts"),
  prisms: async () => await import("./prisms.ts"),
  ribbons: async () => await import("./ribbons.ts"),
  rings: async () => await import("./rings.ts"),
  roll: async () => await import("./roll.ts"),
  spools: async () => await import("./spools.ts"),
  strata: async () => await import("./strata.ts"),
  tide: async () => await import("./tide.ts"),
  triad: async () => await import("./triad.ts"),
  tube: async () => await import("./tube.ts"),
  voronoi: async () => await import("./voronoi.ts"),
  vortex: async () => await import("./vortex.ts"),
  wavetable: async () => await import("./wavetable.ts"),
};
