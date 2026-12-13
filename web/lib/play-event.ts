// Whoever starts playing announces it, and every other player on the page (the showcase decks, the
// product videos, the lessons' films and stems, the Pole Field labs) pauses. Each player names
// itself with a slug of its own, and ignores its own announcement.
export const PLAY_EVENT = "hba:showcase-play";

interface PlayDetail {
  readonly slug: string;
}

// The slug an announcement carries, or undefined for an event that is not one.
export const getPlayEventSlug = (event: Event): string | undefined => {
  if (!(event instanceof CustomEvent)) {
    return undefined;
  }
  const detail: unknown = event.detail;
  if (
    typeof detail === "object" &&
    detail !== null &&
    "slug" in detail &&
    typeof detail.slug === "string"
  ) {
    return detail.slug;
  }
  return undefined;
};

export const dispatchPlay = (
  slug: string,
  target: EventTarget = window
): void => {
  const detail: PlayDetail = { slug };
  target.dispatchEvent(new CustomEvent(PLAY_EVENT, { detail }));
};

// Calls `listener` with the slug of every announcement; returns the call that stops listening.
export const onPlay = (
  listener: (slug: string | undefined) => void,
  target: EventTarget = window
): (() => void) => {
  const handle = (event: Event) => {
    listener(getPlayEventSlug(event));
  };
  target.addEventListener(PLAY_EVENT, handle);
  return () => {
    target.removeEventListener(PLAY_EVENT, handle);
  };
};
