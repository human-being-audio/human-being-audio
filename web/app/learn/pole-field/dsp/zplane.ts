// Z-plane bilinear geometry, log-polar trilinear cube morphing, and transfer-function evaluation.
import { FACTORY_CUBES, NUM_STAGES, SAMPLE_RATE } from "./cubes.ts";
import type { CubeCorner, CubeCorners, DipoleStage } from "./cubes.ts";

export type Complex = readonly [number, number];

export interface StageZPoint {
  poleR: number;
  poleTheta: number;
  zeroR: number;
  zeroTheta: number;
}

export interface HzQ {
  hz: number;
  q: number;
}

export interface ResolvedLattice {
  stages: DipoleStage[];
  makeupLinear: number;
}

export interface LatticeInput {
  stages: readonly DipoleStage[];
  makeupLinear?: number;
}

export interface ResolveLatticeOptions {
  cubeIndex?: number;
  morphX?: number;
  morphY?: number;
  morphZ?: number;
  freqSemitones?: number;
  resAmount?: number;
  transform?: number;
  activeStages?: number;
  topology?: number;
  customCorner?: CubeCorner | null;
}

export interface PolarComparisonPoint {
  r: number;
  theta: number;
  hz: number;
  q: number;
}

export interface PolarComparison {
  cartesian: PolarComparisonPoint;
  polar: PolarComparisonPoint;
}

export const clamp = (v: number, lo: number, hi: number): number =>
  Math.max(lo, Math.min(hi, v));

export const cAdd = (a: Complex, b: Complex): Complex => [
  a[0] + b[0],
  a[1] + b[1],
];

export const cSub = (a: Complex, b: Complex): Complex => [
  a[0] - b[0],
  a[1] - b[1],
];

export const cMul = (a: Complex, b: Complex): Complex => [
  a[0] * b[0] - a[1] * b[1],
  a[0] * b[1] + a[1] * b[0],
];

export const cDiv = (a: Complex, b: Complex): Complex => {
  const d = b[0] * b[0] + b[1] * b[1] + 1e-30;
  return [(a[0] * b[0] + a[1] * b[1]) / d, (a[1] * b[0] - a[0] * b[1]) / d];
};

export const cAbs = (a: Complex): number => Math.hypot(a[0], a[1]);

export const cArg = (a: Complex): number => Math.atan2(a[1], a[0]);

const linTrilerp = (
  c000: number,
  c100: number,
  c010: number,
  c110: number,
  c001: number,
  c101: number,
  c011: number,
  c111: number,
  x: number,
  y: number,
  z: number
): number => {
  const c00 = c000 + (c100 - c000) * x;
  const c10 = c010 + (c110 - c010) * x;
  const c01 = c001 + (c101 - c001) * x;
  const c11 = c011 + (c111 - c011) * x;
  const c0 = c00 + (c10 - c00) * y;
  const c1 = c01 + (c11 - c01) * y;
  return c0 + (c1 - c0) * z;
};

const logTrilerp = (
  c000: number,
  c100: number,
  c010: number,
  c110: number,
  c001: number,
  c101: number,
  c011: number,
  c111: number,
  x: number,
  y: number,
  z: number
): number =>
  Math.exp(
    linTrilerp(
      Math.log(Math.max(1e-4, c000)),
      Math.log(Math.max(1e-4, c100)),
      Math.log(Math.max(1e-4, c010)),
      Math.log(Math.max(1e-4, c110)),
      Math.log(Math.max(1e-4, c001)),
      Math.log(Math.max(1e-4, c101)),
      Math.log(Math.max(1e-4, c011)),
      Math.log(Math.max(1e-4, c111)),
      x,
      y,
      z
    )
  );

const bilinearRoot = (
  hz: number,
  q: number,
  fs: number
): { r: number; theta: number } => {
  const g = Math.tan((Math.PI * clamp(hz, 20, 0.47 * fs)) / fs);
  const k = 1 / clamp(q, 0.5, 45);
  const disc = Math.max(0, 1 - 0.25 * k * k);
  const sc: Complex = [-0.5 * g * k, g * Math.sqrt(disc)];
  const z = cDiv([1 + sc[0], sc[1]], [1 - sc[0], -sc[1]]);
  return {
    r: clamp(cAbs(z), 0, 0.999),
    theta: clamp(Math.abs(cArg(z)), 0, Math.PI),
  };
};

export const stageZPoint = (
  stage: DipoleStage,
  sampleRate = SAMPLE_RATE
): StageZPoint => {
  const fs = Math.max(sampleRate, 22_050);
  const p = bilinearRoot(stage.poleHz, stage.poleQ, fs);
  const z = bilinearRoot(stage.zeroHz, stage.zeroQ, fs);
  return { poleR: p.r, poleTheta: p.theta, zeroR: z.r, zeroTheta: z.theta };
};

export const zPointToHzQ = (
  r: number,
  theta: number,
  sampleRate = SAMPLE_RATE
): HzQ => {
  const fs = Math.max(sampleRate, 22_050);
  const rc = clamp(r, 0.08, 0.994);
  const tc = clamp(theta, 0.02, Math.PI - 0.04);
  const z: Complex = [rc * Math.cos(tc), rc * Math.sin(tc)];
  const s = cDiv([z[0] - 1, z[1]], [z[0] + 1, z[1]]);
  const g = Math.max(1e-4, cAbs(s));
  const hz = clamp((Math.atan(g) * fs) / Math.PI, 40, 0.45 * fs);
  const k = clamp((-2 * s[0]) / g, 1 / 42, 2);
  const q = clamp(1 / k, 0.5, 42);
  return { hz, q };
};

export const evaluateStageH = (
  stage: DipoleStage,
  hz: number,
  sampleRate = SAMPLE_RATE
): Complex => {
  const fs = Math.max(sampleRate, 22_050);
  const gEval = Math.tan((Math.PI * clamp(hz, 10, 0.48 * fs)) / fs);
  const gp = Math.tan((Math.PI * clamp(stage.poleHz, 20, 0.47 * fs)) / fs);
  const gz = Math.tan((Math.PI * clamp(stage.zeroHz, 20, 0.47 * fs)) / fs);
  const kp = 1 / clamp(stage.poleQ, 0.5, 45);
  const kz = 1 / clamp(stage.zeroQ, 0.5, 24);
  const r = gz / gp;
  const norm = 1 / Math.max(0.25, r);
  const w = gEval / gp;
  const s2 = -w * w;
  const num: Complex = [norm * (s2 + r * r), norm * (r * kz * w)];
  const den: Complex = [s2 + 1, kp * w];
  return cDiv(num, den);
};

export const evaluateMagnitudeDb = (
  lattice: LatticeInput,
  activeStages = NUM_STAGES,
  topology = 0,
  hz = 1000,
  sampleRate = SAMPLE_RATE
): number => {
  const n = clamp(activeStages, 1, lattice.stages.length);
  const fs = Math.max(sampleRate, 22_050);
  const gEval = Math.tan((Math.PI * clamp(hz, 10, 0.48 * fs)) / fs);

  const stageBpH = (s: DipoleStage): Complex => {
    const gp = Math.tan((Math.PI * clamp(s.poleHz, 20, 0.47 * fs)) / fs);
    const kp = 1 / clamp(s.poleQ, 0.5, 45);
    const w = gEval / gp;
    return cDiv([0, Math.sqrt(kp) * w], [1 - w * w, kp * w]);
  };

  let total: Complex = [1, 0];
  if (topology === 0) {
    for (let i = 0; i < n; i += 1) {
      total = cMul(total, evaluateStageH(lattice.stages[i], hz, fs));
    }
  } else if (topology === 2) {
    total = [0, 0];
    const invSqrtN = 1 / Math.sqrt(n);
    for (let i = 0; i < n; i += 1) {
      const sign = i % 2 === 0 ? invSqrtN : -invSqrtN;
      const h = stageBpH(lattice.stages[i]);
      total = cAdd(total, [sign * h[0], sign * h[1]]);
    }
  } else {
    let a: Complex = [1, 0];
    let b: Complex = [1, 0];
    for (let i = 0; i < n; i += 1) {
      if (i % 2 === 0) {
        a = cMul(a, evaluateStageH(lattice.stages[i], hz, fs));
      } else {
        b = cMul(b, evaluateStageH(lattice.stages[i], hz, fs));
      }
    }
    total = [0.5 * (a[0] + b[0]), 0.5 * (a[1] + b[1])];
  }
  const mag = cAbs(total) * (lattice.makeupLinear ?? 1);
  return 20 * Math.log10(Math.max(mag, 1e-4));
};

const warpStage = (
  poleHz: number,
  poleQ: number,
  zeroHz: number,
  zeroQ: number,
  freqMul: number,
  xform: number,
  resScale: number,
  clampedRes: number
): DipoleStage => {
  const ratio = zeroHz / Math.max(poleHz, 20);
  const warpedRatio = ratio ** (1 + 0.85 * xform) * 2 ** (0.35 * xform);
  const finalPoleHz = clamp(poleHz * freqMul, 30, 18_500);
  return {
    poleHz: finalPoleHz,
    poleQ: clamp(poleQ * resScale, 0.55, 45),
    zeroHz: clamp(finalPoleHz * warpedRatio, 30, 19_500),
    zeroQ: clamp(zeroQ * (0.55 + 0.75 * clampedRes), 0.55, 24),
  };
};

const resolveCubeStages = (
  corners: CubeCorners,
  x: number,
  y: number,
  z: number,
  freqMul: number,
  xform: number,
  resScale: number,
  clampedRes: number
): { stages: DipoleStage[]; cornerMakeupDb: number } => {
  const cornerMakeupDb = linTrilerp(
    corners[0].makeupDb,
    corners[1].makeupDb,
    corners[2].makeupDb,
    corners[3].makeupDb,
    corners[4].makeupDb,
    corners[5].makeupDb,
    corners[6].makeupDb,
    corners[7].makeupDb,
    x,
    y,
    z
  );
  const stages: DipoleStage[] = [];
  for (let s = 0; s < NUM_STAGES; s += 1) {
    const pf = logTrilerp(
      corners[0].stages[s].poleHz,
      corners[1].stages[s].poleHz,
      corners[2].stages[s].poleHz,
      corners[3].stages[s].poleHz,
      corners[4].stages[s].poleHz,
      corners[5].stages[s].poleHz,
      corners[6].stages[s].poleHz,
      corners[7].stages[s].poleHz,
      x,
      y,
      z
    );
    const pq = logTrilerp(
      corners[0].stages[s].poleQ,
      corners[1].stages[s].poleQ,
      corners[2].stages[s].poleQ,
      corners[3].stages[s].poleQ,
      corners[4].stages[s].poleQ,
      corners[5].stages[s].poleQ,
      corners[6].stages[s].poleQ,
      corners[7].stages[s].poleQ,
      x,
      y,
      z
    );
    const zf = logTrilerp(
      corners[0].stages[s].zeroHz,
      corners[1].stages[s].zeroHz,
      corners[2].stages[s].zeroHz,
      corners[3].stages[s].zeroHz,
      corners[4].stages[s].zeroHz,
      corners[5].stages[s].zeroHz,
      corners[6].stages[s].zeroHz,
      corners[7].stages[s].zeroHz,
      x,
      y,
      z
    );
    const zq = logTrilerp(
      corners[0].stages[s].zeroQ,
      corners[1].stages[s].zeroQ,
      corners[2].stages[s].zeroQ,
      corners[3].stages[s].zeroQ,
      corners[4].stages[s].zeroQ,
      corners[5].stages[s].zeroQ,
      corners[6].stages[s].zeroQ,
      corners[7].stages[s].zeroQ,
      x,
      y,
      z
    );
    stages.push(
      warpStage(pf, pq, zf, zq, freqMul, xform, resScale, clampedRes)
    );
  }
  return { stages, cornerMakeupDb };
};

const resolveCustomStages = (
  customCorner: CubeCorner,
  freqMul: number,
  xform: number,
  resScale: number,
  clampedRes: number
): { stages: DipoleStage[]; cornerMakeupDb: number } => {
  const stages: DipoleStage[] = [];
  for (let s = 0; s < NUM_STAGES; s += 1) {
    const st = customCorner.stages[s];
    stages.push(
      warpStage(
        st.poleHz,
        st.poleQ,
        st.zeroHz,
        st.zeroQ,
        freqMul,
        xform,
        resScale,
        clampedRes
      )
    );
  }
  return { stages, cornerMakeupDb: customCorner.makeupDb };
};

export const resolveLattice = ({
  cubeIndex = 0,
  morphX = 0.25,
  morphY = 0.25,
  morphZ = 0,
  freqSemitones = 0,
  resAmount = 0.45,
  transform = 0,
  activeStages = 7,
  topology = 0,
  customCorner = null,
}: ResolveLatticeOptions): ResolvedLattice => {
  const cube = FACTORY_CUBES[clamp(cubeIndex, 0, FACTORY_CUBES.length - 1)];
  const x = clamp(morphX, 0, 1);
  const y = clamp(morphY, 0, 1);
  const z = clamp(morphZ, 0, 1);
  const clampedRes = clamp(resAmount, 0, 1);
  const resScale = 0.3 * 15.3 ** clampedRes;
  const xform = clamp(transform, -1, 1);
  const freqMul = 2 ** (freqSemitones / 12);

  const { stages, cornerMakeupDb } =
    customCorner === null
      ? resolveCubeStages(
          cube.corners,
          x,
          y,
          z,
          freqMul,
          xform,
          resScale,
          clampedRes
        )
      : resolveCustomStages(customCorner, freqMul, xform, resScale, clampedRes);

  const probes = [180, 360, 720, 1400, 2800, 5600, 9600];
  let sumSq = 0;
  const rawLattice: ResolvedLattice = { stages, makeupLinear: 1 };
  for (const hz of probes) {
    const db = evaluateMagnitudeDb(
      rawLattice,
      activeStages,
      topology,
      hz,
      SAMPLE_RATE
    );
    const lin = 10 ** (clamp(db, -36, 24) / 20);
    sumSq += lin * lin;
  }
  const passbandEst = Math.sqrt(sumSq / probes.length);
  const maxBoost = topology === 2 ? 3.2 : 2;
  const autoGain = clamp(1 / Math.max(passbandEst, 1e-4), 0.15, maxBoost);
  const resTrimDb =
    (topology === 2 ? -2.2 : -4.8) * Math.max(0, clampedRes - 0.38);
  const fineTrim = 10 ** ((clamp(cornerMakeupDb, -6, 6) + resTrimDb) / 20);
  return { stages, makeupLinear: autoGain * fineTrim };
};

const DEFAULT_COMPARE_START: HzQ = { hz: 220, q: 26 };
const DEFAULT_COMPARE_END: HzQ = { hz: 5200, q: 26 };

export const compareCartesianVsPolar = (
  t: number,
  start: HzQ = DEFAULT_COMPARE_START,
  end: HzQ = DEFAULT_COMPARE_END,
  sampleRate = SAMPLE_RATE
): PolarComparison => {
  const tc = clamp(t, 0, 1);
  const p0 = stageZPoint(
    { poleHz: start.hz, poleQ: start.q, zeroHz: start.hz, zeroQ: 1 },
    sampleRate
  );
  const p1 = stageZPoint(
    { poleHz: end.hz, poleQ: end.q, zeroHz: end.hz, zeroQ: 1 },
    sampleRate
  );

  const x0 = p0.poleR * Math.cos(p0.poleTheta);
  const y0 = p0.poleR * Math.sin(p0.poleTheta);
  const x1 = p1.poleR * Math.cos(p1.poleTheta);
  const y1 = p1.poleR * Math.sin(p1.poleTheta);
  const cartX = x0 + (x1 - x0) * tc;
  const cartY = y0 + (y1 - y0) * tc;
  const cartR = Math.hypot(cartX, cartY);
  const cartTheta = Math.atan2(cartY, cartX);
  const cartHzQ = zPointToHzQ(
    Math.min(cartR, 0.998),
    Math.max(0.02, cartTheta),
    sampleRate
  );

  const polarHz = Math.exp(
    Math.log(start.hz) + (Math.log(end.hz) - Math.log(start.hz)) * tc
  );
  const polarQ = Math.exp(
    Math.log(start.q) + (Math.log(end.q) - Math.log(start.q)) * tc
  );
  const polarPt = stageZPoint(
    { poleHz: polarHz, poleQ: polarQ, zeroHz: polarHz, zeroQ: 1 },
    sampleRate
  );

  return {
    cartesian: { r: cartR, theta: cartTheta, hz: cartHzQ.hz, q: cartHzQ.q },
    polar: {
      r: polarPt.poleR,
      theta: polarPt.poleTheta,
      hz: polarHz,
      q: polarQ,
    },
  };
};
