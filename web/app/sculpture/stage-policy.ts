// Policy for skipping automatic loading of the Three.js WebGPU 3D stage where the ~1.2 MB raw
// (~328 KB gzipped) bundle hurts more than it helps: Save-Data, 2G connections, reduced-data
// preferences, and compact phone viewports. Visitors can always opt in via the "Enable 3D" button.

export type StageSkipReason =
  | "save-data"
  | "reduced-data"
  | "small-screen"
  | null;

export interface StagePolicyEnv {
  readonly effectiveType?: string;
  readonly narrowViewport?: boolean;
  readonly reducedData?: boolean;
  readonly saveData?: boolean;
}

export const STAGE_COMPACT_QUERY = "(max-width: 47.99rem)";

export const evaluateStagePolicy = ({
  effectiveType,
  narrowViewport,
  reducedData,
  saveData,
}: StagePolicyEnv): StageSkipReason => {
  if (
    saveData === true ||
    effectiveType === "slow-2g" ||
    effectiveType === "2g"
  ) {
    return "save-data";
  }
  if (reducedData === true) {
    return "reduced-data";
  }
  if (narrowViewport === true) {
    return "small-screen";
  }
  return null;
};

export const skipReasonStatus = (
  reason: Exclude<StageSkipReason, null>
): string => {
  if (reason === "save-data") {
    return "3D paused · data saver";
  }
  if (reason === "reduced-data") {
    return "3D paused · reduced data";
  }
  return "3D paused · compact screen";
};

const readNetworkInfo = (): {
  effectiveType?: string;
  saveData?: boolean;
} => {
  const connection: unknown = Reflect.get(navigator, "connection");
  if (typeof connection !== "object" || connection === null) {
    return {};
  }
  const effectiveType: unknown = Reflect.get(connection, "effectiveType");
  const saveData: unknown = Reflect.get(connection, "saveData");
  return {
    ...(typeof effectiveType === "string" ? { effectiveType } : {}),
    ...(typeof saveData === "boolean" ? { saveData } : {}),
  };
};

export const readStagePolicyEnv = (): StagePolicyEnv => ({
  ...readNetworkInfo(),
  narrowViewport: globalThis.matchMedia(STAGE_COMPACT_QUERY).matches,
  reducedData: globalThis.matchMedia("(prefers-reduced-data: reduce)").matches,
});
