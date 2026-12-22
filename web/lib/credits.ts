import type { ProductSlug } from "./catalog.ts";

// The published work a plug-in is built on, as its own source or documents cite it. `source` is the
// repository file that cites it and `cites` the words there that do: tests/how-we-build.test.ts
// fails when the citation leaves the file, so a credit never outlives the code it names.
export interface Credit {
  work: string;
  by: string;
  source: string;
  cites: string;
}

// A shared DSP header's citations: every plug-in whose sources include the header is built on them.
export interface SharedCredit extends Credit {
  header: string;
}

export const PRODUCT_CREDITS: Partial<Record<ProductSlug, readonly Credit[]>> =
  {
    "livecut-redux": [
      {
        by: "Remy Muller",
        cites: "Remy Muller's original Livecut",
        source: "products/livecut-redux/README.md",
        work: "Livecut, the plugin it rewrites",
      },
      {
        by: "Nick Collins",
        cites: "Nick Collins' [BBCut]",
        source: "products/livecut-redux/README.md",
        work: "The BBCut cutting procedures",
      },
      {
        by: "J. P. Bello",
        cites: "described by J. P. Bello",
        source: "products/livecut-redux/src/engine/OnsetDetector.h",
        work: "Onset detection",
      },
    ],
    "tract-form": [
      {
        by: "Yamaha",
        cites: "inspired the voiced and unvoiced pairing",
        source: "products/tract-form/README.md",
        work: "FS1R voiced and unvoiced operators",
      },
    ],
    "pole-field": [
      {
        by: "Burg; Durand and Kerner",
        cites: "Burg LPC + Durand-Kerner complex root finder",
        source: "products/pole-field/core/include/pf/cubes.h",
        work: "Linear prediction and the root finder that imprints a sound",
      },
    ],
    "torus-glide": [
      {
        by: "Shepard and Risset",
        cites: "Shepard-Risset bass & chord spirals",
        source: "products/torus-glide/README.md",
        work: "Endlessly rising and falling tones",
      },
      {
        by: "Tymoczko",
        cites: "Tymoczko minimal-distance voice-leading solver",
        source: "products/torus-glide/core/include/tg/chord_matrix.h",
        work: "Minimal-distance voice leading",
      },
    ],
    "prism-vein": [
      {
        by: "Peterson and Barney",
        cites: "Peterson and Barney's averages for an adult voice",
        source: "products/prism-vein/core/src/resonator.cpp",
        work: "Vowel formant frequencies",
      },
    ],
    resolvent: [
      {
        by: "Henderson and Solomon, DAFx 2019",
        cites: "Henderson & Solomon, DAFx 2019",
        source: "products/resolvent/README.md",
        work: "Audio transport",
      },
      {
        by: "Laroche and Dolson, WASPAA 1999",
        cites: "Laroche & Dolson, WASPAA 1999",
        source: "products/resolvent/README.md",
        work: "Phase-vocoder pitch shifting",
      },
    ],
    "phase-weld": [
      {
        by: "Orchard and Bedrosian",
        cites: "Orchard/Bedrosian elliptic bilinear Hilbert network",
        source: "products/phase-weld/README.md",
        work: "The Hilbert network of the kick and sub phase lock",
      },
    ],
    lumenverb: [
      {
        by: "Jot",
        cites: "Jot multiband FDN absorption shelf",
        source: "products/lumenverb/engine/src/tone_stage.h",
        work: "Frequency-dependent absorption in a feedback delay network",
      },
      {
        by: "Schroeder",
        cites: "stereo Schroeder micro-diffuser",
        source: "products/lumenverb/README.md",
        work: "Allpass diffusion",
      },
    ],
    sendust: [
      {
        by: "Välimäki, Parker and Abel, 2010",
        cites: "A spring tank after Valimaki, Parker and Abel (2010)",
        source: "products/sendust/engine/src/space.h",
        work: "The spring reverb",
      },
    ],
    "peak-mantle": [
      {
        by: "Giannoulis, Massberg and Reiss, JAES 2012",
        cites: "Giannoulis/Massberg/Reiss JAES 2012",
        source: "products/peak-mantle/engine/src/ott_stage.h",
        work: "Compressor gain ballistics",
      },
      {
        by: "ITU-R BS.1770-4",
        cites: "ITU-R BS.1770-4",
        source: "products/peak-mantle/README.md",
        work: "Loudness metering",
      },
    ],
    "orbit-tension": [
      {
        by: "Van der Pol",
        cites: "`Van der Pol` — envelope-tracked bounded discrete relaxation",
        source: "products/orbit-tension/README.md",
        work: "The relaxation oscillator",
      },
      {
        by: "Schroeder and Griesinger",
        cites: "Schroeder/Griesinger allpass diffuser",
        source: "products/orbit-tension/engine/src/engine.cpp",
        work: "Allpass diffusion",
      },
    ],
    vitrelith: [
      {
        by: "Thiran",
        cites: "Thiran fractional delay",
        source: "web/lib/manuals/vitrelith.ts",
        work: "Fractional delay in the waveguides",
      },
      {
        by: "Chladni",
        cites: "Chladni Plate",
        source: "products/vitrelith/README.md",
        work: "Plate modes",
      },
    ],
  };

export const SHARED_CREDITS: readonly SharedCredit[] = [
  {
    by: "Parker, Zavalishin and Le Bivic, DAFx-16; Bilbao, Esqueda, Parker and Välimäki, DAFx-17",
    cites: "Parker, Zavalishin, Le Bivic",
    header: "adaa.h",
    source: "modules/dsp/include/hba/dsp/adaa.h",
    work: "Antiderivative antialiasing for saturation",
  },
  {
    by: "Andrew Simper, Cytomic",
    cites: "after Andrew Simper, Cytomic",
    header: "svf.h",
    source: "modules/dsp/include/hba/dsp/svf.h",
    work: "The trapezoidal state-variable filter",
  },
  {
    by: "Vadim Zavalishin",
    cites: 'V. Zavalishin, "The Art of VA Filter Design"',
    header: "va_filter.h",
    source: "modules/dsp/include/hba/dsp/va_filter.h",
    work: "Virtual analog filters",
  },
  {
    by: "Laurent de Soras",
    cites: "HIIR 1.50 by Laurent de Soras",
    header: "oversampling.h",
    source: "modules/dsp/third_party/hiir/VENDORED.md",
    work: "HIIR, the oversampling filters",
  },
  {
    by: "Laurent de Soras",
    cites: "Laurent de Soras's",
    header: "freq_shift.h",
    source: "modules/dsp/include/hba/dsp/freq_shift.h",
    work: "The frequency shifter's allpass pair",
  },
  {
    by: "Geraint Luff",
    cites: "Geraint Luff's design",
    header: "limiter.h",
    source: "modules/dsp/include/hba/dsp/limiter.h",
    work: "The true-peak limiter",
  },
  {
    by: "Robert Bristow-Johnson",
    cites: "RBJ Audio EQ Cookbook",
    header: "biquad.h",
    source: "modules/dsp/include/hba/dsp/biquad.h",
    work: "The Audio EQ Cookbook filters",
  },
  {
    by: "de Cheveigné and Kawahara, 2002",
    cites: "YIN CMNDF (De Cheveigne & Kawahara 2002)",
    header: "extrema_ola.h",
    source: "modules/dsp/include/hba/dsp/extrema_ola.h",
    work: "YIN pitch detection",
  },
  {
    by: "Fagerström et al., DAFx-22",
    cites: "Fagerstrom et al., DAFx-22",
    header: "scattering.h",
    source: "modules/dsp/include/hba/dsp/scattering.h",
    work: "Velvet noise",
  },
  {
    by: "Jiles and Atherton, 1986; Chowdhury, DAFx-19",
    cites: "Jiles-Atherton (1986) / Chowdhury (DAFx-19)",
    header: "wdf.h",
    source: "modules/dsp/include/hba/dsp/wdf.h",
    work: "Magnetic tape hysteresis",
  },
  {
    by: "Zwicker and Terhardt, 1980; Johnston, 1988",
    cites: "Zwicker & Terhardt (1980)",
    header: "bark_masking.h",
    source: "modules/dsp/include/hba/dsp/bark_masking.h",
    work: "Critical bands and masking",
  },
  {
    by: "Schroeder, 1970",
    cites: "Closed-form Schroeder (1970) low-crest phases",
    header: "harmonic_phase.h",
    source: "modules/dsp/include/hba/dsp/harmonic_phase.h",
    work: "Low-crest-factor harmonic phases",
  },
];
