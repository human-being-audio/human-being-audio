import type { ClickEvent } from "../lib/analytics-events.ts";

// A link's data-track names the event app/track-clicks.tsx counts for it, so a name that is not a
// click event in lib/analytics-events.ts fails to compile where it is written.
declare module "react" {
  interface HTMLAttributes<T> {
    "data-track"?: ClickEvent;
  }
}
