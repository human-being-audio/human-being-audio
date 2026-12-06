// The first three factory cubes (8 corners each), mirrored from products/pole-field/core/src/factory_cubes_data.cpp.

export interface DipoleStage {
  poleHz: number;
  poleQ: number;
  zeroHz: number;
  zeroQ: number;
}

export interface CubeCorner {
  makeupDb: number;
  stages: readonly DipoleStage[];
}

export type CubeCornerNames = readonly [
  string,
  string,
  string,
  string,
  string,
  string,
  string,
  string,
];

export type CubeCorners = readonly [
  CubeCorner,
  CubeCorner,
  CubeCorner,
  CubeCorner,
  CubeCorner,
  CubeCorner,
  CubeCorner,
  CubeCorner,
];

export interface FactoryCube {
  id: string;
  name: string;
  description: string;
  cornerNames: CubeCornerNames;
  corners: CubeCorners;
}

export const SAMPLE_RATE = 48_000;
export const NUM_STAGES = 7;

export const FACTORY_CUBES: readonly FactoryCube[] = [
  {
    id: "neuro-chew",
    name: "Neuro Chew",
    description: "Iconic E-MU Morpheus talking neuro bass cube",
    cornerNames: [
      "Vocal chew",
      "Phaser comb",
      "Hollow acid",
      "Metal ridge",
      "u-Throat",
      "Triple notch",
      "Razor formant",
      "Acid scream",
    ],
    corners: [
      {
        makeupDb: 0,
        stages: [
          { poleHz: 290, poleQ: 4.2, zeroHz: 410, zeroQ: 3.6 },
          { poleHz: 660, poleQ: 5.8, zeroHz: 520, zeroQ: 4.4 },
          { poleHz: 1420, poleQ: 6.2, zeroHz: 1820, zeroQ: 5 },
          { poleHz: 2380, poleQ: 6.6, zeroHz: 1980, zeroQ: 5.2 },
          { poleHz: 3450, poleQ: 5.6, zeroHz: 4350, zeroQ: 4.6 },
          { poleHz: 5600, poleQ: 4.4, zeroHz: 4700, zeroQ: 3.8 },
          { poleHz: 9400, poleQ: 3.2, zeroHz: 11_800, zeroQ: 2.8 },
        ],
      },
      {
        makeupDb: 0.5,
        stages: [
          { poleHz: 185, poleQ: 4.6, zeroHz: 235, zeroQ: 7.2 },
          { poleHz: 450, poleQ: 5.2, zeroHz: 355, zeroQ: 7.6 },
          { poleHz: 920, poleQ: 5.8, zeroHz: 1180, zeroQ: 8 },
          { poleHz: 1860, poleQ: 6.2, zeroHz: 1480, zeroQ: 7.8 },
          { poleHz: 3520, poleQ: 5.6, zeroHz: 4480, zeroQ: 7.2 },
          { poleHz: 6450, poleQ: 4.6, zeroHz: 5200, zeroQ: 6.2 },
          { poleHz: 11_200, poleQ: 3.4, zeroHz: 13_600, zeroQ: 4.8 },
        ],
      },
      {
        makeupDb: 0,
        stages: [
          { poleHz: 170, poleQ: 5.4, zeroHz: 285, zeroQ: 4.4 },
          { poleHz: 510, poleQ: 5, zeroHz: 395, zeroQ: 6.2 },
          { poleHz: 1040, poleQ: 3.8, zeroHz: 1380, zeroQ: 7.2 },
          { poleHz: 1820, poleQ: 7.2, zeroHz: 1480, zeroQ: 5 },
          { poleHz: 3120, poleQ: 5.4, zeroHz: 3980, zeroQ: 5.8 },
          { poleHz: 5450, poleQ: 4.2, zeroHz: 4450, zeroQ: 4.4 },
          { poleHz: 9600, poleQ: 3.2, zeroHz: 12_100, zeroQ: 3.4 },
        ],
      },
      {
        makeupDb: -0.5,
        stages: [
          { poleHz: 250, poleQ: 4.4, zeroHz: 310, zeroQ: 4.8 },
          { poleHz: 640, poleQ: 6.8, zeroHz: 520, zeroQ: 5.6 },
          { poleHz: 1490, poleQ: 7.8, zeroHz: 1790, zeroQ: 6.4 },
          { poleHz: 2680, poleQ: 7.6, zeroHz: 2240, zeroQ: 6.2 },
          { poleHz: 4350, poleQ: 7, zeroHz: 5120, zeroQ: 5.8 },
          { poleHz: 6900, poleQ: 5.8, zeroHz: 5850, zeroQ: 5 },
          { poleHz: 10_800, poleQ: 4.4, zeroHz: 12_800, zeroQ: 4 },
        ],
      },
      {
        makeupDb: 0,
        stages: [
          { poleHz: 220, poleQ: 5.8, zeroHz: 360, zeroQ: 4.8 },
          { poleHz: 580, poleQ: 6.2, zeroHz: 450, zeroQ: 5.6 },
          { poleHz: 1220, poleQ: 3.6, zeroHz: 1620, zeroQ: 6.6 },
          { poleHz: 2320, poleQ: 6, zeroHz: 1920, zeroQ: 5 },
          { poleHz: 3250, poleQ: 5.4, zeroHz: 4180, zeroQ: 5 },
          { poleHz: 5300, poleQ: 3.8, zeroHz: 4350, zeroQ: 4.2 },
          { poleHz: 8800, poleQ: 2.8, zeroHz: 11_400, zeroQ: 3 },
        ],
      },
      {
        makeupDb: 0.5,
        stages: [
          { poleHz: 210, poleQ: 4, zeroHz: 305, zeroQ: 8.4 },
          { poleHz: 540, poleQ: 4.8, zeroHz: 420, zeroQ: 8.8 },
          { poleHz: 1140, poleQ: 6, zeroHz: 1480, zeroQ: 9.2 },
          { poleHz: 2150, poleQ: 6.6, zeroHz: 1720, zeroQ: 8.6 },
          { poleHz: 3920, poleQ: 5.4, zeroHz: 4980, zeroQ: 7.4 },
          { poleHz: 6850, poleQ: 4.4, zeroHz: 5600, zeroQ: 6.2 },
          { poleHz: 11_400, poleQ: 3.2, zeroHz: 13_800, zeroQ: 4.6 },
        ],
      },
      {
        makeupDb: -0.5,
        stages: [
          { poleHz: 340, poleQ: 6.4, zeroHz: 480, zeroQ: 5.6 },
          { poleHz: 860, poleQ: 7.4, zeroHz: 680, zeroQ: 6.4 },
          { poleHz: 1920, poleQ: 8, zeroHz: 2360, zeroQ: 6.6 },
          { poleHz: 2940, poleQ: 7.4, zeroHz: 2450, zeroQ: 6 },
          { poleHz: 4250, poleQ: 6.2, zeroHz: 5200, zeroQ: 5.2 },
          { poleHz: 6650, poleQ: 5, zeroHz: 5550, zeroQ: 4.6 },
          { poleHz: 10_200, poleQ: 3.8, zeroHz: 12_400, zeroQ: 3.6 },
        ],
      },
      {
        makeupDb: -0.5,
        stages: [
          { poleHz: 280, poleQ: 6, zeroHz: 205, zeroQ: 4.6 },
          { poleHz: 760, poleQ: 7, zeroHz: 940, zeroQ: 5.4 },
          { poleHz: 1640, poleQ: 7.8, zeroHz: 1320, zeroQ: 6.2 },
          { poleHz: 3080, poleQ: 7.4, zeroHz: 3780, zeroQ: 6 },
          { poleHz: 5100, poleQ: 6.2, zeroHz: 4200, zeroQ: 5.2 },
          { poleHz: 7900, poleQ: 5, zeroHz: 9500, zeroQ: 4.4 },
          { poleHz: 11_800, poleQ: 3.8, zeroHz: 9800, zeroQ: 3.6 },
        ],
      },
    ],
  },
  {
    id: "vocal-matrix",
    name: "Vocal Matrix",
    description: "Hyper-articulate 8-vowel / anti-formant cube",
    cornerNames: [
      "Ah /a/",
      "Ee /i/",
      "Oh /o/",
      "Oo /u/",
      "Ae /æ/",
      "Eh /e/",
      "Nasal /n/",
      "Whisper",
    ],
    corners: [
      {
        makeupDb: 0,
        stages: [
          { poleHz: 620, poleQ: 6.2, zeroHz: 820, zeroQ: 4.4 },
          { poleHz: 1080, poleQ: 6.8, zeroHz: 860, zeroQ: 4.8 },
          { poleHz: 2280, poleQ: 6.6, zeroHz: 2760, zeroQ: 4.6 },
          { poleHz: 2680, poleQ: 6, zeroHz: 2180, zeroQ: 4.4 },
          { poleHz: 3450, poleQ: 5.2, zeroHz: 4300, zeroQ: 4 },
          { poleHz: 5600, poleQ: 3.6, zeroHz: 4650, zeroQ: 3.2 },
          { poleHz: 9200, poleQ: 2.6, zeroHz: 11_500, zeroQ: 2.4 },
        ],
      },
      {
        makeupDb: 0,
        stages: [
          { poleHz: 270, poleQ: 5.8, zeroHz: 420, zeroQ: 5.4 },
          { poleHz: 920, poleQ: 3.2, zeroHz: 680, zeroQ: 6 },
          { poleHz: 2150, poleQ: 7.2, zeroHz: 2680, zeroQ: 5 },
          { poleHz: 2950, poleQ: 6.8, zeroHz: 2420, zeroQ: 4.8 },
          { poleHz: 3680, poleQ: 6, zeroHz: 4550, zeroQ: 4.4 },
          { poleHz: 5900, poleQ: 3.8, zeroHz: 4900, zeroQ: 3.2 },
          { poleHz: 9600, poleQ: 2.8, zeroHz: 11_800, zeroQ: 2.4 },
        ],
      },
      {
        makeupDb: 0,
        stages: [
          { poleHz: 420, poleQ: 6.2, zeroHz: 580, zeroQ: 4.8 },
          { poleHz: 780, poleQ: 6.8, zeroHz: 610, zeroQ: 5.4 },
          { poleHz: 1620, poleQ: 3.2, zeroHz: 2120, zeroQ: 5.8 },
          { poleHz: 2460, poleQ: 6, zeroHz: 1980, zeroQ: 4.8 },
          { poleHz: 3200, poleQ: 5, zeroHz: 4050, zeroQ: 4.2 },
          { poleHz: 5400, poleQ: 3.2, zeroHz: 4450, zeroQ: 3 },
          { poleHz: 8800, poleQ: 2.4, zeroHz: 11_000, zeroQ: 2.2 },
        ],
      },
      {
        makeupDb: 0,
        stages: [
          { poleHz: 310, poleQ: 6.5, zeroHz: 440, zeroQ: 5 },
          { poleHz: 640, poleQ: 6.8, zeroHz: 490, zeroQ: 5.8 },
          { poleHz: 1380, poleQ: 2.8, zeroHz: 1860, zeroQ: 6.4 },
          { poleHz: 2380, poleQ: 5.6, zeroHz: 1920, zeroQ: 4.8 },
          { poleHz: 3150, poleQ: 4.6, zeroHz: 3950, zeroQ: 4.2 },
          { poleHz: 5200, poleQ: 3, zeroHz: 4300, zeroQ: 2.8 },
          { poleHz: 8400, poleQ: 2.2, zeroHz: 10_600, zeroQ: 2.2 },
        ],
      },
      {
        makeupDb: -0.5,
        stages: [
          { poleHz: 660, poleQ: 6.6, zeroHz: 890, zeroQ: 4.8 },
          { poleHz: 1720, poleQ: 7, zeroHz: 1340, zeroQ: 5.2 },
          { poleHz: 2420, poleQ: 6.6, zeroHz: 2960, zeroQ: 4.8 },
          { poleHz: 3350, poleQ: 5.8, zeroHz: 2740, zeroQ: 4.4 },
          { poleHz: 4250, poleQ: 5, zeroHz: 5200, zeroQ: 4 },
          { poleHz: 6400, poleQ: 3.6, zeroHz: 5350, zeroQ: 3.2 },
          { poleHz: 9800, poleQ: 2.6, zeroHz: 12_100, zeroQ: 2.4 },
        ],
      },
      {
        makeupDb: 0,
        stages: [
          { poleHz: 440, poleQ: 6, zeroHz: 620, zeroQ: 4.8 },
          { poleHz: 1640, poleQ: 7, zeroHz: 1260, zeroQ: 5.2 },
          { poleHz: 2480, poleQ: 6.6, zeroHz: 3050, zeroQ: 4.8 },
          { poleHz: 3180, poleQ: 5.8, zeroHz: 2600, zeroQ: 4.6 },
          { poleHz: 4100, poleQ: 4.8, zeroHz: 5050, zeroQ: 4 },
          { poleHz: 6200, poleQ: 3.4, zeroHz: 5150, zeroQ: 3 },
          { poleHz: 9400, poleQ: 2.4, zeroHz: 11_600, zeroQ: 2.2 },
        ],
      },
      {
        makeupDb: 0,
        stages: [
          { poleHz: 280, poleQ: 5.4, zeroHz: 440, zeroQ: 7.8 },
          { poleHz: 1140, poleQ: 7.4, zeroHz: 860, zeroQ: 7.4 },
          { poleHz: 2120, poleQ: 6.4, zeroHz: 2650, zeroQ: 7 },
          { poleHz: 3050, poleQ: 5.8, zeroHz: 2480, zeroQ: 6.2 },
          { poleHz: 4300, poleQ: 4.8, zeroHz: 5300, zeroQ: 5.2 },
          { poleHz: 6600, poleQ: 3.6, zeroHz: 5450, zeroQ: 4 },
          { poleHz: 10_000, poleQ: 2.8, zeroHz: 12_300, zeroQ: 3 },
        ],
      },
      {
        makeupDb: 0,
        stages: [
          { poleHz: 420, poleQ: 3.2, zeroHz: 310, zeroQ: 5.4 },
          { poleHz: 1280, poleQ: 5.4, zeroHz: 1640, zeroQ: 6 },
          { poleHz: 2350, poleQ: 6.8, zeroHz: 1880, zeroQ: 5.6 },
          { poleHz: 3600, poleQ: 6.6, zeroHz: 4450, zeroQ: 5.4 },
          { poleHz: 5200, poleQ: 5.8, zeroHz: 4250, zeroQ: 4.8 },
          { poleHz: 7400, poleQ: 4.6, zeroHz: 9100, zeroQ: 4 },
          { poleHz: 11_000, poleQ: 3.6, zeroHz: 9100, zeroQ: 3.4 },
        ],
      },
    ],
  },
  {
    id: "phase-razor",
    name: "Phase Razor",
    description: "Ultra-deep alternating notches & liquid comb sweeps",
    cornerNames: [
      "Deep comb",
      "Inverse rip",
      "Dual scoop",
      "Tube cavity",
      "Wide phase",
      "Jet notch",
      "Hollow sweep",
      "Steel pipe",
    ],
    corners: [
      {
        makeupDb: 0.5,
        stages: [
          { poleHz: 160, poleQ: 4.6, zeroHz: 205, zeroQ: 9.5 },
          { poleHz: 360, poleQ: 4.8, zeroHz: 285, zeroQ: 9.5 },
          { poleHz: 740, poleQ: 5.2, zeroHz: 930, zeroQ: 9.5 },
          { poleHz: 1520, poleQ: 5.6, zeroHz: 1210, zeroQ: 9.5 },
          { poleHz: 3040, poleQ: 5.4, zeroHz: 3820, zeroQ: 9 },
          { poleHz: 5900, poleQ: 4.6, zeroHz: 4750, zeroQ: 8.2 },
          { poleHz: 10_800, poleQ: 3.6, zeroHz: 13_200, zeroQ: 6.8 },
        ],
      },
      {
        makeupDb: 0.5,
        stages: [
          { poleHz: 220, poleQ: 5.2, zeroHz: 175, zeroQ: 9.2 },
          { poleHz: 490, poleQ: 5.6, zeroHz: 615, zeroQ: 9.4 },
          { poleHz: 1080, poleQ: 6, zeroHz: 860, zeroQ: 9.4 },
          { poleHz: 2260, poleQ: 6.2, zeroHz: 2840, zeroQ: 9.2 },
          { poleHz: 4520, poleQ: 5.6, zeroHz: 3640, zeroQ: 8.6 },
          { poleHz: 8100, poleQ: 4.4, zeroHz: 10_100, zeroQ: 7.6 },
          { poleHz: 12_600, poleQ: 3.4, zeroHz: 10_200, zeroQ: 6.4 },
        ],
      },
      {
        makeupDb: 0.5,
        stages: [
          { poleHz: 250, poleQ: 5.8, zeroHz: 365, zeroQ: 9.8 },
          { poleHz: 540, poleQ: 3.6, zeroHz: 395, zeroQ: 9.8 },
          { poleHz: 960, poleQ: 5.8, zeroHz: 1380, zeroQ: 9.8 },
          { poleHz: 1920, poleQ: 3.8, zeroHz: 1460, zeroQ: 9.6 },
          { poleHz: 3550, poleQ: 6, zeroHz: 4750, zeroQ: 8.8 },
          { poleHz: 6600, poleQ: 4.2, zeroHz: 5150, zeroQ: 7.2 },
          { poleHz: 11_200, poleQ: 3, zeroHz: 13_800, zeroQ: 5.4 },
        ],
      },
      {
        makeupDb: 0,
        stages: [
          { poleHz: 195, poleQ: 6.6, zeroHz: 290, zeroQ: 6.4 },
          { poleHz: 585, poleQ: 6.6, zeroHz: 415, zeroQ: 6.4 },
          { poleHz: 975, poleQ: 6.4, zeroHz: 1280, zeroQ: 6.4 },
          { poleHz: 1560, poleQ: 6.2, zeroHz: 1210, zeroQ: 6.4 },
          { poleHz: 2540, poleQ: 5.8, zeroHz: 3250, zeroQ: 6 },
          { poleHz: 4480, poleQ: 5, zeroHz: 3550, zeroQ: 5.2 },
          { poleHz: 7800, poleQ: 4, zeroHz: 9800, zeroQ: 4.2 },
        ],
      },
      {
        makeupDb: 0.5,
        stages: [
          { poleHz: 140, poleQ: 5.4, zeroHz: 200, zeroQ: 9.6 },
          { poleHz: 390, poleQ: 5.8, zeroHz: 285, zeroQ: 9.6 },
          { poleHz: 940, poleQ: 6.2, zeroHz: 1310, zeroQ: 9.6 },
          { poleHz: 2180, poleQ: 6.4, zeroHz: 1620, zeroQ: 9.2 },
          { poleHz: 4600, poleQ: 5.8, zeroHz: 6200, zeroQ: 8.4 },
          { poleHz: 8400, poleQ: 4.6, zeroHz: 6450, zeroQ: 7 },
          { poleHz: 13_000, poleQ: 3.2, zeroHz: 15_200, zeroQ: 5.4 },
        ],
      },
      {
        makeupDb: 0,
        stages: [
          { poleHz: 310, poleQ: 6.2, zeroHz: 235, zeroQ: 9.6 },
          { poleHz: 780, poleQ: 6.6, zeroHz: 1020, zeroQ: 9.6 },
          { poleHz: 1840, poleQ: 6.8, zeroHz: 1400, zeroQ: 9.6 },
          { poleHz: 3900, poleQ: 6.4, zeroHz: 4980, zeroQ: 9 },
          { poleHz: 7200, poleQ: 5.6, zeroHz: 5750, zeroQ: 8 },
          { poleHz: 10_800, poleQ: 4.2, zeroHz: 13_200, zeroQ: 6.6 },
          { poleHz: 14_400, poleQ: 3, zeroHz: 11_800, zeroQ: 5.2 },
        ],
      },
      {
        makeupDb: 0.5,
        stages: [
          { poleHz: 180, poleQ: 4.2, zeroHz: 275, zeroQ: 9.8 },
          { poleHz: 640, poleQ: 6.6, zeroHz: 455, zeroQ: 9.8 },
          { poleHz: 1320, poleQ: 4.4, zeroHz: 1840, zeroQ: 9.8 },
          { poleHz: 2680, poleQ: 6.8, zeroHz: 1980, zeroQ: 9.4 },
          { poleHz: 5200, poleQ: 4.8, zeroHz: 6900, zeroQ: 8.4 },
          { poleHz: 8800, poleQ: 4.2, zeroHz: 6800, zeroQ: 7 },
          { poleHz: 12_800, poleQ: 3, zeroHz: 15_000, zeroQ: 5.2 },
        ],
      },
      {
        makeupDb: -0.5,
        stages: [
          { poleHz: 240, poleQ: 7.2, zeroHz: 345, zeroQ: 7 },
          { poleHz: 720, poleQ: 7, zeroHz: 520, zeroQ: 7 },
          { poleHz: 1280, poleQ: 6.8, zeroHz: 1680, zeroQ: 7 },
          { poleHz: 2120, poleQ: 6.6, zeroHz: 1620, zeroQ: 6.8 },
          { poleHz: 3420, poleQ: 6, zeroHz: 4350, zeroQ: 6.2 },
          { poleHz: 5680, poleQ: 5, zeroHz: 4480, zeroQ: 5.2 },
          { poleHz: 9200, poleQ: 4, zeroHz: 11_400, zeroQ: 4.2 },
        ],
      },
    ],
  },
];
