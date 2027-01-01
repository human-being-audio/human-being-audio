// Every custom event the site counts with Vercel Analytics, and what each may carry. A name not on
// this list would start a count of its own that no report reads. Vercel's plan allows an event two
// properties.
interface AnalyticsCatalogue {
  // A press of a Buy link (app/track-clicks.tsx): the store key, and the visit's utm_source.
  buy: { readonly product: string; readonly source?: string };
  // A press of a download link: the plug-in and the platform it is for.
  download: { readonly os: string; readonly product: string };
  // The same press from a visit that landed with a utm_source, counted again to carry it.
  download_source: { readonly product: string; readonly source: string };
  // Polar's return to /thanks (app/thanks/track-once.tsx).
  checkout_completed: Readonly<Record<string, never>>;
  // /api/checkout opening a Polar checkout: the store key, and the utm_source the Buy link carried.
  checkout_started: { readonly product: string; readonly source?: string };
  // A request to join the email list: the plug-in page and the visit's utm_source the form sent.
  signup: { readonly product?: string; readonly source?: string };
  // A Confirm that verifiably added an address. A lost reply can leave the count low.
  subscribed: Readonly<Record<string, never>>;
}

export type AnalyticsEvent = keyof AnalyticsCatalogue;

export type EventProperties<Event extends AnalyticsEvent> =
  AnalyticsCatalogue[Event];

// What a count of `Event` takes after its name: its properties, which may be left out when the
// event carries nothing or only what it may leave out.
export type EventArguments<Event extends AnalyticsEvent> =
  EventProperties<Event> extends Readonly<Record<string, never>>
    ? [properties?: EventProperties<Event>]
    : object extends EventProperties<Event>
      ? [properties?: EventProperties<Event>]
      : [properties: EventProperties<Event>];

// The events that carry nothing, which a page can count by name alone.
export type BareEvent = {
  [Event in AnalyticsEvent]: AnalyticsCatalogue[Event] extends Readonly<
    Record<string, never>
  >
    ? Event
    : never;
}[AnalyticsEvent];

export const ANALYTICS_EVENTS = [
  "buy",
  "download",
  "download_source",
  "checkout_completed",
  "checkout_started",
  "signup",
  "subscribed",
] as const satisfies readonly AnalyticsEvent[];

// An event's properties as Vercel Analytics takes them: an object is refused.
export type AnalyticsProperties = Readonly<
  Record<string, string | number | boolean | null | undefined>
>;

// The events a link names in its data-track attribute.
export const CLICK_EVENTS = [
  "buy",
  "download",
] as const satisfies readonly AnalyticsEvent[];

export type ClickEvent = (typeof CLICK_EVENTS)[number];

export type SentEvent = {
  readonly [Event in AnalyticsEvent]: readonly [
    name: Event,
    properties: EventProperties<Event>,
  ];
}[AnalyticsEvent];

// What a press of a link marked data-track sends: read from the page, so a name that is not a click
// event, or a link without its product (or a download without its platform), sends nothing.
// `source` is the utm_source the visit landed with.
export const clickEvents = (
  link: Readonly<Partial<Record<"os" | "product" | "track", string>>>,
  source: string | undefined
): readonly SentEvent[] => {
  const { os = "", product = "", track } = link;
  if (product === "") {
    return [];
  }
  if (track === "buy") {
    return [["buy", source === undefined ? { product } : { product, source }]];
  }
  if (track !== "download" || os === "") {
    return [];
  }
  const download: SentEvent = ["download", { os, product }];
  return source === undefined
    ? [download]
    : [download, ["download_source", { product, source }]];
};
