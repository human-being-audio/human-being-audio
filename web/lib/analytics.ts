// A URL fragment never reaches the server, and a plug-in's "What's new" link puts the installed
// version there for the changelog page to read: no analytics event may carry it either.
export const withoutFragment = <Event extends { url: string }>(
  event: Event
): Event => {
  const url = new URL(event.url);
  url.hash = "";
  return { ...event, url: url.href };
};
