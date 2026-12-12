import { readRepoFile } from "./evidence-fs.ts";
import { parseSessions } from "./youtube.ts";
import type { Sessions } from "./youtube.ts";

// The Product Sessions films' order and section titles, as film/series holds them.
const json = (relative: string): unknown => {
  const parsed: unknown = JSON.parse(readRepoFile(relative));
  return parsed;
};

export const readSessions = (): Sessions =>
  parseSessions(
    json("film/series/direction.json"),
    json("film/series/instruments/chapters.json"),
    json("film/series/effects/chapters.json")
  );
