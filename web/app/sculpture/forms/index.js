// One sculpture per plug-in (lib/catalog.mjs `form`). Each module's default export builds its form
// into `kit.group` and may return update(dt, moving), called every frame the form is on screen.
//
// kit: { THREE, TSL, U, stage, group, solid, wire, wireOpacity, accent, helpers, addons }
//   U        shared uniforms: time, bars (the plug-in's tempo), slice, formant, open, chaos (the
//            console's macros, 0–1), twist, squash (drag springs), hit, swell, seed
//   solid    0 → 1 while the form prints in; wire is its blueprint, shown first
//   accent   the plug-in's colour, linear sRGB
//   helpers  deform(p) (twist and squash), printIn(material, solid) → seam glow, glassMaterial(),
//            wireMaterial(glow, opacity), filmThickness(lo, hi), spectrum(t), fresnel(), seedInt
//   addons   three's example geometries the forms use (RoundedBoxGeometry)
// Forms import nothing themselves (three arrives in the kit), so tests can load this registry.
import dipole from "./dipole.js";
import geodesic from "./geodesic.js";
import helix from "./helix.js";
import knot from "./knot.js";
import lattice from "./lattice.js";
import membrane from "./membrane.js";
import monoliths from "./monoliths.js";
import panels from "./panels.js";
import piston from "./piston.js";
import prisms from "./prisms.js";
import rings from "./rings.js";
import strata from "./strata.js";
import triad from "./triad.js";
import tube from "./tube.js";
import wavetable from "./wavetable.js";

export const FORM_BUILDERS = {
  monoliths,
  prisms,
  rings,
  tube,
  helix,
  membrane,
  strata,
  piston,
  lattice,
  knot,
  wavetable,
  geodesic,
  triad,
  dipole,
  panels,
};
