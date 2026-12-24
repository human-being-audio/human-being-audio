# Mac mini playback baseline · 11 December 2026

**Continuum is the first place to look for a periodic CPU spike. Tract Form, Vitrelith and Pole Field used the most sustained callback CPU. Livecut Redux had the largest footprint.** These findings apply to the listed programs and workloads.

[Paired optimization trials](#paired-optimization-trials) · [Protocol and commands](../README.md) · [Per-trial CSV including executable SHA-256](trials.csv)

## What ran

Apple M2 Pro Mac mini (Mac14,12), 12 physical cores, 32 GiB, arm64, macOS 27.0.1 (26A434). One instance at a time with no editor or audio device. Protocol 1 at 48 kHz, 64 and 256 samples, factory program index 1, live quality, seed 2027. Three independent launches per condition with two seconds of active warm-up and four measured seconds each. The 138 plug-in trials produced 258,750 measured callbacks. Six more trials measured the empty host.

CPU is median callback thread time per second of audio, expressed as a percentage of one core. The p99 columns show medians of the three per-run 99th percentiles as a percentage of the 64-sample deadline. Each row counts wall-time overruns across 9,000 callbacks at 64 and 2,250 at 256. MiB is the median increase in process footprint at the end of the 64-sample runs.

| Plug-in | Program | CPU 64 | CPU 256 | p99 CPU 64 | p99 wall 64 | Wall overruns 64 / 256 | MiB |
|---|---|---:|---:|---:|---:|---:|---:|
| Tract Form | Bristol Chest Reese | 52.2% | 43.1% | 70.8% | 75.8% | 14 / 0 | 18.3 |
| Vitrelith | Berlin Pipe Stab | 46.6% | 39.9% | 64.6% | 68.1% | 20 / 0 | 12.6 |
| Pole Field | Asym Tube Subterranean | 38.9% | 39.6% | 52.2% | 69.9% | 27 / 3 | 12.5 |
| Halide | Silver Tines | 33.5% | 28.8% | 70.6% | 72.2% | 18 / 0 | 16.3 |
| Lineage | Velvet Horizon | 23.3% | 26.5% | 44.1% | 67.9% | 34 / 1 | 17.8 |
| Crestline | 808 Saturation | 20.5% | 20.6% | 48.7% | 63.0% | 24 / 1 | 15.0 |
| Valence | Liquid Silk Roller | 20.5% | 20.0% | 44.5% | 45.3% | 17 / 0 | 22.3 |
| Remanence | Berlin Chord Echo | 19.1% | 18.6% | 40.6% | 46.2% | 13 / 1 | 15.1 |
| Bench | Sine Body Glaze | 18.6% | 16.6% | 63.1% | 74.9% | 18 / 0 | 12.4 |
| Diptych | Hot Ladder | 16.8% | 16.1% | 35.5% | 41.8% | 27 / 1 | 13.0 |
| Torus Glide | Sub Abyss Fall 4Bar | 16.4% | 12.9% | 34.8% | 40.2% | 12 / 0 | 10.2 |
| Tessera | Glacial Choir | 15.7% | 17.4% | 38.7% | 46.8% | 19 / 1 | 28.2 |
| Aperture | Club Plate | 13.3% | 12.3% | 27.6% | 33.6% | 11 / 1 | 15.4 |
| Strike Body | Steel Snap | 13.2% | 13.4% | 28.8% | 33.2% | 8 / 0 | 9.7 |
| Conduit | Vocal Wings Center Out | 12.8% | 10.1% | 52.6% | 69.2% | 14 / 2 | 10.7 |
| Coriolis | Reese VDP Snarl | 11.5% | 10.6% | 23.6% | 28.0% | 13 / 0 | 32.4 |
| Vernier | Midnight Reese | 10.8% | 9.5% | 24.3% | 27.1% | 10 / 1 | 26.0 |
| Recoil | 909 Hat Riser | 9.8% | 9.4% | 22.4% | 26.7% | 4 / 2 | 15.1 |
| Prism Vein | Cathedral Bells | 8.6% | 7.3% | 18.4% | 26.6% | 11 / 0 | 10.5 |
| Continuum | Key Lock | 7.6% | 7.5% | 61.3% | 68.9% | 9 / 1 | 19.0 |
| Datum | Scalpel F1 | 6.6% | 5.8% | 26.2% | 27.5% | 6 / 0 | 13.0 |
| Cutline | Liquid | 4.3% | 3.9% | 10.2% | 12.2% | 3 / 0 | 12.1 |
| Livecut Redux | Cut Breaks | 3.9% | 3.0% | 9.0% | 13.6% | 2 / 0 | 87.8 |

## Where the time went

At 64 samples the budget was 1.333 ms. Of 207,000 plug-in callbacks, 334 took longer and 1,641 finished late including start delay. At 256 the budget was 5.333 ms. Of 51,750 callbacks, 15 took longer and 82 finished late. The empty host had zero wall-time overruns but finished late four times at 64 and once at 256. Its median callback CPU was 0.047% and 0.014% respectively. Its whole-process CPU was 1.73% and 1.17%.

**Two callbacks exceeded the budget on the CPU clock.** Both were in Continuum, Key Lock, at 64 samples. In run 2, active block 2,546 used 1.421 ms CPU over 1.646 ms elapsed. In run 3, block 2,354 used 1.381 ms CPU over 1.380 ms elapsed. The CPU reads bracket the wall clock reads, so their intervals can differ slightly. Of the 349 elapsed overruns, 291 used less than half a block of CPU. The longest, Tessera run 2 at 64, took 21.748 ms elapsed with only 0.359 ms of thread CPU. Check host scheduling and waits before assigning this time to computation. No audio-device dropout was measured.

Continuum's [4,096-point transform](https://github.com/human-being-audio/human-being-audio/blob/aead641e5653df779c7b8cb51b66cc46719f3719/products/continuum/core/include/cn/dsp_law.h) advances [one quarter-window](https://github.com/human-being-audio/human-being-audio/blob/aead641e5653df779c7b8cb51b66cc46719f3719/modules/dsp/include/hba/dsp/stft.h) at a time. The first two runs suggested a CPU spike on this schedule. Counting the stopped priming block and 1,500 warm-up blocks predicts active indices 2, 18, 34 and so on. In the third run the median was 625 µs at those positions and 66 µs elsewhere. The other two products below use 2,048-point transforms at the selected quality. In **each** product all 90 of the most expensive 64-sample callbacks by CPU (30 per trial) landed on the corresponding boundary. This identifies a processing stage to profile. It does not isolate the cost of the transform from the other work in that frame.

| Effect | Hop in samples | Median CPU at boundary, µs, runs 1 / 2 / 3 | Other blocks, µs |
|---|---:|---:|---:|
| [Continuum](https://github.com/human-being-audio/human-being-audio/blob/aead641e5653df779c7b8cb51b66cc46719f3719/products/continuum/engine/src/engine.cpp) | 1,024 | 549 / 585 / 625 | 73 / 64 / 66 |
| [Bench](https://github.com/human-being-audio/human-being-audio/blob/ae41c45bc78177fa4c3cd1ececf1bc838e104828/products/bench/engine/src/engine.cpp) | 512 | 524 / 524 / 506 | 193 / 194 / 181 |
| [Conduit](https://github.com/human-being-audio/human-being-audio/blob/ae41c45bc78177fa4c3cd1ececf1bc838e104828/products/conduit/engine/src/engine.cpp) | 512 | 412 / 465 / 454 | 105 / 117 / 115 |

## What to profile next

The 64-sample mean CPU readings ranged from 45.0–54.5% for Tract Form, 45.8–48.5% for Vitrelith and 38.8–40.8% for Pole Field. The first two ranges overlap. Use the measurements to prioritize experiments and avoid claiming a precise rank from three trials.

Separate runs used macOS `sample` for four seconds at a requested 1 ms interval during the same 64-sample passage. Sample counts below are top-of-stack observations within each profile. Sampling cadence, inlining and waiting affect them. They cannot predict a speedup. The timings in the table exclude every profiling run.

| Product | Observations | Experiment worth running |
|---|---|---|
| Tract Form | `laneSpeedIndex` 148, `modTick` 118 and `log2` 102. The stacks include lane resolution under the control tick. | Count repeated speed selections with identical inputs, including routed modulation. Check whether any can be reused exactly. |
| Pole Field | `log` 164, `exp` 87 and `resolveLattice` 80. | Trace the inputs that invalidate lattice coefficients. Compare a stationary patch with an automated morph before considering reuse. |
| Vitrelith | `Engine::Impl::process` 224, `PluginProcessor::processBlock` 131 and `runModulators` 50. | Separate per-voice and shared work with the same gated chord at one, two and four voices. The optimized stack alone does not identify a particular resonator. |
| Continuum | `TruePeakDetector::process` 317 and `updateControl` 133. | Split profiling by hop position. A common full-run stack need not explain the rare spike. Keep the output protection and latency fixed. |

The host's JUCE parameter cache also appears in all four profiles. The empty host skips the VST3 adapter, so subtracting that control would still leave host work in a DSP estimate. Recheck promising paths at engine level and with the same VST3 in a DAW.

## Livecut Redux memory check

In a separate three-run series at 96 kHz with 64-sample blocks, the median end footprint increase rose from **87.81 to 126.08 MiB**. Before active playback it was already 87.34 and 125.64 MiB respectively. From warm-up end through the four measured seconds growth was 0.11 and 0.09 MiB. The short window cannot rule out slow leaks.

The [processor's preparation](../../../products/livecut-redux/src/PluginProcessor.cpp) creates stereo float storage at eight bytes per frame. At 48 kHz, [rolling bars](../../../products/livecut-redux/src/RollingBarCapture.h) hold 64 seconds, [Wet Hold](../../../products/livecut-redux/src/engine/WetHold.h) three × 16 seconds, [audition](../../../products/livecut-redux/src/AuditionPlayer.cpp) three × 12 seconds plus a 2 ms tail, [phrase capture](../../../products/livecut-redux/src/PhraseCapture.h) two × 16 seconds, and [source history](../../../products/livecut-redux/src/engine/Cutter.cpp) 24.022 seconds plus two frames at zero latency. Bars and audition hit their frame caps at 48 kHz. Together these capacities predict 74.72 and 112.81 MiB, an increase of 38.10 MiB against the observed 38.27 MiB. This is a capacity estimate. Independent heap profiling is needed to attribute individual allocations. A focused question is whether unused audition slots could stay unallocated until the first preview without adding audio-thread work, shortening history or delaying preview.

## Reproducibility

All 46 product and buffer combinations except **Lineage at 64** repeated the same output fingerprint within the combination. Velvet Horizon produced three different fingerprints there, with peaks of 0.872, 0.826 and 0.752. At 256 all three matched. The preset requests an asynchronous Strata print. Check when the print becomes available and repeat with a stopped pre-roll before using a bitwise comparison. Three additional runs at 64 using Velvet Analog Reese (program 12, generated mix zero) yielded one fingerprint. That changes several parameters and cannot establish the cause or audibility of the difference.

The VST3 binaries came from two sources. The 18 release packages matched their published SHA-256 digests. Livecut Redux 2.2.3 was built from `aead641e5653df779c7b8cb51b66cc46719f3719`, the other 17 from `ae41c45bc78177fa4c3cd1ececf1bc838e104828`. Cutline 4.0.0, Continuum 2.0.0, Remanence 2.0.0, Vernier 1.0.0 and Vitrelith 1.0.0 were built locally from `aead641e` using the release preset with LTO, arm64 only and Apple Clang 21.0.0. All bundles passed code signature verification. Executable hashes were checked again after measurement. Build both sides from source for an optimization comparison.

The [trial data](trials.csv) combine the catalog screen, the 96 kHz Livecut Redux check and the Lineage program 12 check, each with its own empty-host controls. The `series` column identifies those groups. The initial host recorded parameters labeled Quality. The later setup check also read Oversample (Valence 2× and Crestline 8×). Blank entries indicate no recorded value. All selected program names matched the catalog. A separate verification pass checked the processor's serialized program for all 23 products at both block sizes and program zero at 64. The additional session check happens outside the timed region. A replay of Continuum after that change reproduced the exact fingerprint, latency, peak and RMS.

## Paired optimization trials

**Livecut Redux saved over 13 MiB in every pair before preview use. Neither CPU experiment reached its target.** The [paired trial table](paired-trials.csv) records both sides, order, binary hashes, levels, latency and controls. The [catalog screen](#what-ran) prompted these experiments. Its timings do not serve as the reference build here.

### Preselected outcomes

| Workload at 64 frames | Metric | Target saving | Median paired saving | Range of pair savings | Improved |
|---|---|---:|---:|---:|---:|
| [Livecut Redux](https://linear.app/brainstrike/issue/HBA-323), Cut Breaks, 48 kHz | End footprint | 12 MiB | **13.25 MiB** | 13.22 to 13.31 MiB | 3/3 |
| Livecut Redux, Cut Breaks, 96 kHz | End footprint | 12 MiB | **13.28 MiB** | 13.20 to 13.30 MiB | 3/3 |
| [Tract Form](https://linear.app/brainstrike/issue/HBA-322), Bristol Chest Reese, 48 kHz | Mean callback CPU | 10% | 1.49% | −6.12% to 18.99% | 5/6 |
| [Continuum](https://linear.app/brainstrike/issue/HBA-321), Key Lock, 48 kHz | Median CPU at 1,024-frame boundary | 15% | 2.44% | −14.68% to 9.08% | 4/6 |

Positive savings mean lower cost. A pair is two consecutive launches with the same input. All results include every planned pair. Ranges describe the observed runs. With only six CPU pairs and substantial variation, the data do not establish a general playback speedup.

**Livecut Redux.** Allocate preview storage on demand in the UI-owned slot before publication. At 48 kHz the median increase in the host's physical footprint fell from 87.77 to 74.47 MiB, at 96 kHz from 125.91 to 112.70 MiB. Independently, requested bytes in audition preparation fell by 13,824,072 at each rate. Each slot holds its largest preview until reinitialization, so the maximum retained preview capacity is unchanged. Larger previews can take additional UI-thread time. The host trials measured playback without an editor. Separate randomized preview tests checked the changed path.

**Tract Form.** Reuse fixed lane settings and modulation targets within each call, resolve display timing on the last control tick, and leave smoothing and routing at their existing rate. The median of per-run mean callback CPU went from 51.12% to 50.24% of one core. The median per-run p99 went from 71.54% to 70.47% of the deadline. Neither side exceeded the CPU budget. Elapsed overruns numbered 35 and 24.

**Continuum.** Compare display bins by power, reuse the weakest visible arc until replacement, share equal pitch compensation and skip exact-unity normalization. Median boundary cost went from 595 to 588 µs. Average CPU rose by a median paired 4.23%, and p99 CPU rose by 3.70%. CPU overruns went from 14 to 7 in 18,000 callbacks per build. All 21 were at spectral boundaries. Elapsed overruns went from 24 to 18. This is insufficient evidence of a fix. The run-to-run variation extends to time spent outside the spectral updates.

### Method

The [tracking issue](https://linear.app/brainstrike/issue/HBA-320) and linked tickets set the metrics and targets before measurement. Both sides used the same arm64 Release preset with LTO and Apple Clang 21 on the same 32 GiB M2 Pro Mac mini. A was a clean source export of `aead641e5653df779c7b8cb51b66cc46719f3719`. B was the corresponding local experiment. The [protocol](../README.md) held the probe and program fixed. No profiling, test suites or builds ran during playback. No DAW, UI, sound device or second instance was active in the test host.

Each series used program 1, seed 2027, two seconds of warm-up and four recorded seconds per process. Use the paired command in the protocol with these arguments. The output directory must differ between runs.

| Series | Product and arguments | Pairs per product |
|---|---|---:|
| primary | `continuum tract-form --blocks 64 --repeats 6` | 6 |
| memory48 | `livecut-redux --blocks 64 --repeats 3` | 3 |
| memory96 | `livecut-redux --rate 96000 --blocks 64 --repeats 3` | 3 |
| large | `continuum tract-form --blocks 256 --repeats 2` | 2 |

A single empty host ran in each round. The primary series balanced AB and BA three times per product. Each memory series ran BA, AB, BA. The savings in the table use each pair's difference before taking the median. The before and after figures in the text are separate column medians. For Continuum the hop is 1,024 samples and includes the stopped prime and active warm-up in its phase. The other products have no hop hypothesis here.

### Cross-checks

- **256 frames.** Tract Form's two CPU savings were 2.10% and 15.44%. One candidate run had five elapsed overruns, all under budget on the CPU clock. Continuum's median boundary cost rose 39.40% in one pair and fell 35.48% in the other. These short controls cannot reliably quantify the effect at a larger block size.
- **Signal integrity.** All 44 plug-in launches (132,000 measured callbacks) matched within each condition on fingerprint, RMS, peak, reported quality where available and latency. Another 14 launches measured the empty host. Tract Form reported 108 frames at 4×, Continuum 4,195 frames and Livecut zero. A matching fingerprint is a screen. Separate exact comparisons below cover the audio directly.
- **Factory sounds.** At 48 kHz, render each file in each bank's `programs.txt` through both builds with `--preset <file> --out <wav>`. Tract Form used `tf-render --bars 1 --bpm 174 --note 29 --velocity 1 --rate 48000 --os 4`. Continuum used `cn-render --bars 1 --bpm 172 --sr 48000 --audition break --notes 48,52,55 --tail 0`. All outputs were finite and non-silent. All 58 Tract Form and 45 Continuum stereo float renders matched byte for byte (4,536,006 and 3,013,965 frames respectively).
- **Livecut preview.** A separate harness randomized 9,028 play and stop commands at 44.1, 48, 96 and 192 kHz. Stereo audio and playback state matched across 3,102,525 frames. No callback allocations were observed. Address, undefined behavior and thread sanitizer stress runs exercised concurrent commands, re-preparation and playback.
- **Preview cost.** At 48 kHz, 24 fresh process pairs per length timed the preview writer with a prebuilt stereo clip. The first play request took a median 0.034 ms for one second of audio and 0.406 ms for the full 12 seconds, up from 0.010 and 0.184 ms respectively. The median paired increases were 0.022 and 0.233 ms. The fourth 12-second request, reusing storage, took 0.159 ms on the candidate. All requests produced output in the first 64-frame render. This isolates the writer and excludes editor dispatch and audio-device latency.
- **Continuous rendering.** Twelve additional pairs per product alternated AB and BA. For Tract Form, the same CLI on Bristol Chest Reese with three bars used 3.55% less process CPU including file output (3.13–4.63% less). For Continuum, an engine harness running Key Lock on the benchmark mix without pacing measured 4.60% less median elapsed time at the hop (2.54–8.26% less). Outputs were identical. These measurements help isolate work when the core stays busy. They use different clocks and workloads from the primary VST3 trials.
- **Validation.** All 1,130 macOS quick checks on the three candidates passed, including the AU, CLAP and VST3 seals. On Linux arm64 in Ubuntu 26.04 with Clang 22, all 664 RealtimeSanitizer engine checks passed (34 Continuum, 102 Tract Form, 528 Livecut Redux). A separate instrumented Livecut preview test exercised 190,200 callback blocks during concurrent writes and preparation changes.
