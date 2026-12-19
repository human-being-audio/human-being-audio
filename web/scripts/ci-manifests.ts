import { Effect } from "effect";

import { readCiManifests } from "../server/ci-manifests.ts";
import { AppLayer } from "../server/runtime.ts";

const records = await Effect.runPromise(
  readCiManifests.pipe(Effect.provide(AppLayer))
);
console.error(`Read ${Object.keys(records).length} release manifests`);
console.log(`STUDIO_CI_MANIFESTS=${JSON.stringify(records)}`);
