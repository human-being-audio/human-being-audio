import { Effect, Stream } from "effect";

import type { Product } from "../lib/catalog.ts";
import { KNOWN_ISSUE_LABEL, knownIssuesOf } from "../lib/known-issues.ts";
import { Github } from "./github.ts";

// null when GitHub can't be read: the page then links the list instead of claiming there is none.
export const readKnownIssues = Effect.fn("readKnownIssues")(
  function* (product: Pick<Product, "name">) {
    const github = yield* Github;
    const issues = yield* Stream.runCollect(
      github.openIssues(KNOWN_ISSUE_LABEL)
    );
    return knownIssuesOf(product, issues);
  },
  Effect.catchTag("GithubError", ({ cause }) =>
    Effect.logError("The known issues could not be read", cause).pipe(
      Effect.as(null)
    )
  )
);
