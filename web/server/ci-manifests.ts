import { Effect } from "effect";

import { ARCHIVE } from "../lib/catalog.ts";
import { Github, GithubError } from "./github.ts";
import { readCatalog, readExperiments, readFinalRelease } from "./releases.ts";

// Each shard validates the same releases the pages select. Share their immutable files by
// asset id across Next workers and Playwright processes, without caching them between runs.
export const readCiManifests = Effect.gen(function* () {
  const github = yield* Github;
  const records: Record<string, string> = {};
  const recording = Github.of({
    ...github,
    releaseFile: Effect.fnUntraced(function* (url: string, id?: number) {
      if (id === undefined) {
        return yield* Effect.die(new Error(`Missing asset id for ${url}`));
      }
      const text = yield* github.releaseFile(url, id).pipe(
        Effect.mapError(
          (cause) =>
            new GithubError({
              cause: new Error(`Cannot read ${url}: ${cause.message}`, {
                cause,
              }),
            })
        )
      );
      records[String(id)] = text;
      return text;
    }),
  });
  for (const catalog of [readCatalog, readExperiments]) {
    const { errors } = yield* catalog.pipe(
      Effect.provideService(Github, recording)
    );
    const error = errors.values().next().value;
    if (error !== undefined) {
      return yield* Effect.fail(error);
    }
  }
  for (const product of ARCHIVE) {
    yield* readFinalRelease(product).pipe(
      Effect.provideService(Github, recording)
    );
  }
  return records;
});
