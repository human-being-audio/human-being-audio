#!/bin/bash
# Ends a merge-queue build the queue no longer wants. The queue deletes an entry's branch when it drops or rebuilds
# the entry, and GitHub leaves the run going: on 2026-12-07 a dropped build started six jobs in the two minutes after
# it was dropped, with 46 more waiting for the runners the queue's live builds needed.
set -u
[ "${GITHUB_EVENT_NAME:-}" = merge_group ] || exit 0
# Only an empty list says the branch is gone; a request that failed says nothing, and the job carries on.
count=$(gh api "repos/$GITHUB_REPOSITORY/git/matching-refs/${GITHUB_REF#refs/}" --jq length) || exit 0
[ "$count" = 0 ] || exit 0
echo "::notice title=Merge queue::The queue dropped this build's branch, so the run is cancelled."
gh run cancel "$GITHUB_RUN_ID" --repo "$GITHUB_REPOSITORY" || true
exit 1
