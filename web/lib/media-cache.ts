// The posters, videos, sounds and downloads in public/ keep their names when they are replaced, so a
// browser keeps them for an hour, not a year, and after that shows the copy it has while it asks for
// a newer one. Without it, every page asks again for each file it shows before it can show it.
// An hour is under next.config's images.minimumCacheTTL, so an optimised image is not kept any
// longer than it was.
export const MEDIA_CACHE_CONTROL =
  "public, max-age=3600, stale-while-revalidate=86400";

// Every kind of file in public/; tests/media-cache.test.ts fails on one that is missing. A page's
// address has no extension, so a page is never kept by this rule.
export const MEDIA_FILE_TYPES = [
  "flac",
  "m4a",
  "mid",
  "mp3",
  "mp4",
  "svg",
  "vtt",
  "webm",
  "webp",
  "zip",
] as const;

export const mediaCacheRule = {
  headers: [{ key: "Cache-Control", value: MEDIA_CACHE_CONTROL }],
  source: `/:path*.:type(${MEDIA_FILE_TYPES.join("|")})`,
};
