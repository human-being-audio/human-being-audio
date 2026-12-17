// What a hand on the grab zone does to each sculpture. A form listed here plays its own gesture from
// the stage's hand (FormKit.hand, through forms/hand.ts) and its hint says what that is; the stage twists every other
// form when it is dragged and hits it when it is tapped. The pages print the hint, and the hero
// rewrites it as its reel changes form.

import type { SculptureFormId } from "../../lib/catalog.ts";

export const TWIST_HINT = "drag to twist · tap to hit";

const GESTURE_HINTS = {
  caliper: "drag the jaw to set the loop · tap to play it",
  chladni: "drag to pull the string · let go to pluck",
  dipole: "push through the field · tap to weld the phase",
  geodesic: "hold to pull the partials · tap to resolve the chord",
  helix: "stir to glide · let go and it keeps rising",
  horizon: "hold to drive into the ceiling · drag up for more",
  iris: "tap to clap · hold to freeze",
  lattice: "drag across the veins to strum · tap to ring the chord",
  membrane: "tap to strike · hold to mute",
  monoliths: "swipe to slice · tap to stutter",
  octahedron: "hold to raise the fm · drag across to set the ratio",
  panels: "drag on a panel to sweep its filter · tap to ping it",
  pendulum: "tap to drop a ball · hold to drop more",
  piston: "hold to load · let go to kick",
  prisms: "hold to sing · drag to shape the vowel",
  rings: "drag to steer the poles · flick to spin",
  roll: "drag to turn the roll · tap to toggle a note",
  spools: "tap to echo · hold to feed it back",
  strata: "drag to shear the stack · let go and it beats",
  triad: "drag a part out to solo it · tap to fuse them",
  tube: "tap or drag to set steps · they play round the ring",
  voronoi: "hold to scatter grains · drag to sweep the terrain",
  vortex: "pull the core · let go to sling it round",
  wavetable: "press to play a frame · drag to scan and filter",
} satisfies Partial<Record<SculptureFormId, string>>;

const HINTS: ReadonlyMap<string, string> = new Map(
  Object.entries(GESTURE_HINTS)
);

export const GESTURE_FORMS: readonly string[] = [...HINTS.keys()];

export const playsOwnGesture = (form: string | null): boolean =>
  form !== null && HINTS.has(form);

export const gestureHint = (form: string | null): string =>
  (form === null ? undefined : HINTS.get(form)) ?? TWIST_HINT;
