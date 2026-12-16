// What a hand on the grab zone does to each sculpture. A form listed here plays its own gesture from
// the stage's hand (FormKit.hand) and its hint says what that is; the stage twists every other
// form when it is dragged and hits it when it is tapped. The pages print the hint, and the hero
// rewrites it as its reel changes form.

import type { SculptureFormId } from "../../lib/catalog.ts";

export const TWIST_HINT = "drag to twist · tap to hit";

const GESTURE_HINTS = {
  piston: "hold to load · let go to kick",
  rings: "drag to steer the poles · flick to spin",
} satisfies Partial<Record<SculptureFormId, string>>;

const HINTS: ReadonlyMap<string, string> = new Map(
  Object.entries(GESTURE_HINTS)
);

export const GESTURE_FORMS: readonly string[] = [...HINTS.keys()];

export const playsOwnGesture = (form: string | null): boolean =>
  form !== null && HINTS.has(form);

export const gestureHint = (form: string | null): string =>
  (form === null ? undefined : HINTS.get(form)) ?? TWIST_HINT;
