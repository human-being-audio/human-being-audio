// Barrel module re-exporting Pole Field's TypeScript DSP core.
export { FACTORY_CUBES, SAMPLE_RATE } from "./dsp/cubes.ts";
export type {
  CubeCorner,
  CubeCornerNames,
  CubeCorners,
  DipoleStage,
  FactoryCube,
} from "./dsp/cubes.ts";
export {
  compareCartesianVsPolar,
  evaluateMagnitudeDb,
  evaluateStageH,
  resolveLattice,
  stageZPoint,
  zPointToHzQ,
} from "./dsp/zplane.ts";
export type {
  Complex,
  HzQ,
  LatticeInput,
  PolarComparison,
  PolarComparisonPoint,
  ResolveLatticeOptions,
  ResolvedLattice,
  StageZPoint,
} from "./dsp/zplane.ts";
export { evaluateAdaaSpectrum } from "./dsp/adaa.ts";
export type {
  AdaaOversampleRate,
  AdaaShaperKind,
  AdaaSpectrumResult,
} from "./dsp/adaa.ts";
export {
  generateSyntheticImprintSource,
  runBurgLpcImprint,
} from "./dsp/lpc.ts";
export type { ImprintKind, SyntheticImprintSource } from "./dsp/lpc.ts";
export { POLE_FIELD_WORKLET_CODE } from "./dsp/worklet.ts";
