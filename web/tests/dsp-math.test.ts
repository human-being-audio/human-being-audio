import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { test } from "node:test";
import vm from "node:vm";

import {
  compareCartesianVsPolar,
  evaluateAdaaSpectrum,
  evaluateMagnitudeDb,
  FACTORY_CUBES,
  generateSyntheticImprintSource,
  resolveLattice,
  runBurgLpcImprint,
  SAMPLE_RATE,
  stageZPoint,
  zPointToHzQ,
} from "../app/learn/pole-field/dsp-math.ts";
import {
  buchlaAd1,
  buchlaEval,
  hardClipAd1,
  hardClipEval,
  tanhAd1,
  WORKLET_SHAPER_SOURCE,
} from "../app/learn/pole-field/dsp/adaa.ts";

const CUBE_SPLIT_PATTERN = /\n\s*\/\/ \d+: /u;
const CUBE_HEADER_PATTERN = /\{"(?<name>[^"]+)",\s*\{(?<nameList>[^}]*)\}/u;
const CORNER_NAME_PATTERN = /"(?<label>[^"]*)"/gu;
const UNICODE_ESCAPE_PATTERN = /\\u(?<hex>[0-9a-fA-F]{4})/gu;
const MAKE_CORNER_PATTERN =
  /makeCorner\(\{\{(?<body>[\s\S]*?)\}\}(?:,\s*(?<makeup>-?[\d.]+)f)?\)/gu;
const STAGE_TUPLE_PATTERN =
  /\{(?<poleHz>-?[\d.]+)f,\s*(?<poleQ>-?[\d.]+)f,\s*(?<zeroHz>-?[\d.]+)f,\s*(?<zeroQ>-?[\d.]+)f\}/gu;

const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === "object" && value !== null;

interface WorkletSample {
  x: number;
  buchlaEval: number;
  buchlaAd1: number;
  buchlaAd2: number;
  hardClipEval: number;
  hardClipAd1: number;
  hardClipAd2: number;
  tanhAd1: number;
  tanhAd2: number;
}

const isWorkletSample = (value: unknown): value is WorkletSample =>
  isRecord(value) &&
  typeof value.x === "number" &&
  typeof value.buchlaEval === "number" &&
  typeof value.buchlaAd1 === "number" &&
  typeof value.buchlaAd2 === "number" &&
  typeof value.hardClipEval === "number" &&
  typeof value.hardClipAd1 === "number" &&
  typeof value.hardClipAd2 === "number" &&
  typeof value.tanhAd1 === "number" &&
  typeof value.tanhAd2 === "number";

void test("all factory cube corners resolve to strictly stable Z-plane poles inside |z| < 1", () => {
  for (let cubeIndex = 0; cubeIndex < FACTORY_CUBES.length; cubeIndex += 1) {
    const points: readonly (readonly [number, number, number])[] = [
      [0, 0, 0],
      [1, 0, 0],
      [0, 1, 0],
      [1, 1, 1],
      [0.37, 0.62, 0.45],
    ];
    for (const [morphX, morphY, morphZ] of points) {
      const lattice = resolveLattice({
        cubeIndex,
        morphX,
        morphY,
        morphZ,
        resAmount: 0.7,
      });
      assert.equal(lattice.stages.length, 7);
      assert.ok(
        Number.isFinite(lattice.makeupLinear) && lattice.makeupLinear > 0
      );
      for (const stage of lattice.stages) {
        const pt = stageZPoint(stage, SAMPLE_RATE);
        assert.ok(
          pt.poleR > 0 && pt.poleR < 1,
          `unstable pole radius ${pt.poleR}`
        );
        assert.ok(pt.poleTheta > 0 && pt.poleTheta < Math.PI);
      }
      const mag = evaluateMagnitudeDb(lattice, 7, 0, 1000, SAMPLE_RATE);
      assert.ok(Number.isFinite(mag) && mag > -80 && mag < 48);
    }
  }
});

void test("web factory cubes mirror the corners shipped in factory_cubes_data.cpp", () => {
  const cpp = readFileSync(
    new URL(
      "../../products/pole-field/core/src/factory_cubes_data.cpp",
      import.meta.url
    ),
    "utf-8"
  );
  const shipped = new Map<
    string,
    {
      cornerNames: string[];
      corners: {
        makeupDb: number;
        stages: {
          poleHz: number;
          poleQ: number;
          zeroHz: number;
          zeroQ: number;
        }[];
      }[];
    }
  >();
  for (const block of cpp.split(CUBE_SPLIT_PATTERN).slice(1)) {
    const header = CUBE_HEADER_PATTERN.exec(block);
    const name = header?.groups?.name;
    const nameList = header?.groups?.nameList;
    assert.ok(name !== undefined && nameList !== undefined);
    const cornerNames = [...nameList.matchAll(CORNER_NAME_PATTERN)].map(
      (match) =>
        (match.groups?.label ?? "").replaceAll(
          UNICODE_ESCAPE_PATTERN,
          (...args) => {
            const groups: unknown = args.at(-1);
            const hex =
              isRecord(groups) && typeof groups.hex === "string"
                ? groups.hex
                : "0";
            return String.fromCodePoint(Number.parseInt(hex, 16));
          }
        )
    );
    const corners = [...block.matchAll(MAKE_CORNER_PATTERN)].map((match) => ({
      makeupDb: Number(match.groups?.makeup ?? 0),
      stages: [...(match.groups?.body ?? "").matchAll(STAGE_TUPLE_PATTERN)].map(
        (stageMatch) => ({
          poleHz: Number(stageMatch.groups?.poleHz),
          poleQ: Number(stageMatch.groups?.poleQ),
          zeroHz: Number(stageMatch.groups?.zeroHz),
          zeroQ: Number(stageMatch.groups?.zeroQ),
        })
      ),
    }));
    shipped.set(name, { cornerNames, corners });
  }
  assert.ok(shipped.size > 0, "parsed no cubes from factory_cubes_data.cpp");
  for (const cube of FACTORY_CUBES) {
    const shippedCube = shipped.get(cube.name);
    assert.ok(shippedCube !== undefined, `${cube.name} is not a shipped cube`);
    assert.deepEqual(
      cube.cornerNames,
      shippedCube.cornerNames,
      `${cube.name} corner names drifted from C++`
    );
    assert.deepEqual(
      cube.corners,
      shippedCube.corners,
      `${cube.name} corners drifted from C++`
    );
  }
});

void test("inverse bilinear transform zPointToHzQ round-trips stageZPoint accurately", () => {
  const src = { poleHz: 1420, poleQ: 8.5, zeroHz: 2100, zeroQ: 5 };
  const pt = stageZPoint(src, SAMPLE_RATE);
  const back = zPointToHzQ(pt.poleR, pt.poleTheta, SAMPLE_RATE);
  assert.ok(
    Math.abs(back.hz - src.poleHz) < 15,
    `hz roundtrip drift: ${back.hz}`
  );
  assert.ok(
    Math.abs(back.q - src.poleQ) < 0.35,
    `q roundtrip drift: ${back.q}`
  );
});

void test("log-polar interpolation preserves resonance while Cartesian collapses Q at midpoint", () => {
  const mid = compareCartesianVsPolar(
    0.5,
    { hz: 220, q: 26 },
    { hz: 5200, q: 26 },
    SAMPLE_RATE
  );
  assert.ok(Math.abs(mid.polar.q - 26) < 0.05);
  assert.ok(
    mid.cartesian.q < 8,
    `expected Cartesian Q collapse, got ${mid.cartesian.q}`
  );
  assert.ok(mid.polar.r > mid.cartesian.r);
});

void test("ADAA reduces worst inharmonic aliasing peak on driven West Coast wavefolder", () => {
  const res = evaluateAdaaSpectrum(6, 2130, "buchla");
  assert.ok(
    res.reductionDb > 6,
    `expected strong ADAA alias suppression, got ${res.reductionDb} dB`
  );
});

void test("WORKLET_SHAPER_SOURCE is self-contained with unminified canonical ADAA2 identifiers", () => {
  const xs = [-4.2, -1.3, -0.02, 0, 0.02, 1.3, 4.2, 16];
  const evaluated: unknown = vm.runInNewContext(
    `(() => {\n${WORKLET_SHAPER_SOURCE}\nreturn xs.map((x) => ({ x, buchlaEval: buchlaEval(x), buchlaAd1: buchlaAd1(x), buchlaAd2: buchlaAd2(x), hardClipEval: hardClipEval(x), hardClipAd1: hardClipAd1(x), hardClipAd2: hardClipAd2(x), tanhAd1: tanhAd1(x), tanhAd2: tanhAd2(x) }));\n})()`,
    { xs }
  );
  assert.ok(Array.isArray(evaluated));
  assert.equal(evaluated.length, xs.length);
  for (const row of evaluated) {
    assert.ok(isWorkletSample(row));
    assert.ok(Math.abs(row.buchlaEval - buchlaEval(row.x)) < 1e-12);
    assert.ok(Math.abs(row.buchlaAd1 - buchlaAd1(row.x)) < 1e-12);
    assert.ok(Number.isFinite(row.buchlaAd2));
    assert.ok(Math.abs(row.hardClipEval - hardClipEval(row.x)) < 1e-12);
    assert.ok(Math.abs(row.hardClipAd1 - hardClipAd1(row.x)) < 1e-12);
    assert.ok(Number.isFinite(row.hardClipAd2));
    assert.ok(Math.abs(row.tanhAd1 - tanhAd1(row.x)) < 1e-12);
    assert.ok(Number.isFinite(row.tanhAd2));
  }
});

void test("14th-order Burg LPC extracts 7 sorted, strictly stable formant dipole stages", () => {
  const kinds = ["vowel", "snare", "brass", "bell"] as const;
  for (const kind of kinds) {
    const { samples, sampleRate } = generateSyntheticImprintSource(kind);
    const corner = runBurgLpcImprint(samples, sampleRate);
    assert.equal(corner.stages.length, 7);
    for (let index = 0; index < 7; index += 1) {
      const stage = corner.stages[index];
      assert.ok(stage !== undefined);
      assert.ok(
        Number.isFinite(stage.poleHz) &&
          stage.poleHz >= 55 &&
          stage.poleHz <= 14_000
      );
      assert.ok(
        Number.isFinite(stage.poleQ) && stage.poleQ >= 1.3 && stage.poleQ <= 12
      );
      if (index > 0) {
        const previous = corner.stages[index - 1];
        assert.ok(previous !== undefined && stage.poleHz >= previous.poleHz);
      }
      const pt = stageZPoint(stage, SAMPLE_RATE);
      assert.ok(pt.poleR < 1);
    }
  }
});
