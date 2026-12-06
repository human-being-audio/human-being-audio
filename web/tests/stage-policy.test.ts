import assert from "node:assert/strict";
import { test } from "node:test";

import {
  evaluateStagePolicy,
  skipReasonStatus,
} from "../app/sculpture/stage-policy.ts";

void test("evaluateStagePolicy skips 3D on Save-Data, 2G networks, reduced-data, and compact screens", () => {
  assert.equal(evaluateStagePolicy({ saveData: true }), "save-data");
  assert.equal(evaluateStagePolicy({ effectiveType: "2g" }), "save-data");
  assert.equal(evaluateStagePolicy({ effectiveType: "slow-2g" }), "save-data");
  assert.equal(evaluateStagePolicy({ reducedData: true }), "reduced-data");
  assert.equal(evaluateStagePolicy({ narrowViewport: true }), "small-screen");

  // Save-Data takes precedence over viewport size so the status message reflects data saver.
  assert.equal(
    evaluateStagePolicy({ narrowViewport: true, saveData: true }),
    "save-data"
  );
  assert.equal(
    evaluateStagePolicy({ narrowViewport: true, reducedData: true }),
    "reduced-data"
  );

  // Desktop screens on normal networks start the 3D stage automatically.
  assert.equal(
    evaluateStagePolicy({
      effectiveType: "4g",
      narrowViewport: false,
      reducedData: false,
      saveData: false,
    }),
    null
  );
  assert.equal(evaluateStagePolicy({}), null);
});

void test("skipReasonStatus returns clear, distinct pause messages for each policy reason", () => {
  assert.equal(skipReasonStatus("save-data"), "3D paused · data saver");
  assert.equal(skipReasonStatus("reduced-data"), "3D paused · reduced data");
  assert.equal(skipReasonStatus("small-screen"), "3D paused · compact screen");
});
