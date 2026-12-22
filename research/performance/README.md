# VST3 playback benchmark

Measure a plug-in as a single insert or instrument in a running transport. The question is how much of each audio block one instance consumes, how often callbacks run long, and what memory remains in use. The [M2 Pro baseline](m2-pro/) is a reference for triage. It used protocol 1, which started playback 50 ms after selecting the program. The machine, binary, stimulus and playback mode are part of the result.

## Reproduce a run on macOS

Use an Apple Silicon Mac with the Xcode command line tools, CMake 3.25 or newer and Python 3.9 or newer. Use the studio's pinned JUCE, a Release build and native architecture for both the host and the VST3. Close other audio sessions and let compiles finish. Do not run two trials at once. The host opens no audio device, sends no sound to the speakers and creates no editor.

Run from the repository root. Point `--vst3-dir` at a directory containing the trusted bundles directly. A product's own release build works too. Select products by catalog slug or omit them to measure every instrument and effect. Afterbar, a composer, has no factory programs to play, so it is not measured. Choose a new output directory each time.

```sh
cmake -S research/performance -B build/performance -DCMAKE_BUILD_TYPE=Release \
  -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build build/performance --parallel
ctest --test-dir build/performance --output-on-failure
probe=build/performance/vst3-probe_artefacts/Release/vst3-probe
plugins=/Library/Audio/Plug-Ins/VST3

python3 research/performance/run.py --probe "$probe" --vst3-dir "$plugins" --output build/reference
python3 research/performance/report.py build/reference > build/summary.csv
python3 research/performance/report.py build/reference --view trials > build/trials.csv
python3 research/performance/report.py build/reference --view overruns > build/overruns.csv
python3 -m unittest discover -s factory/quality
```

One longer trial series, using a local build of a single product, looks like this.

```sh
vst3=products/vitrelith/build/release/plugin/Vitrelith_artefacts/Release/VST3
"$probe" "$PWD/$vst3/Vitrelith.vst3" chord 48000 64 1 --check
python3 research/performance/run.py vitrelith --probe "$probe" --vst3-dir "$vst3" \
  --output build/chord --blocks 64 --seconds 30 --repeats 5
```

`--check` prepares a silent block, waits until the plug-in is idle, checks the factory program in the plug-in's serialized session and exits. The runner checks the bundle ID, publisher, product, version and program name. A missing binary, failed load, rejected bus layout, missing preset, silent or non-finite render, unchanged latency-aligned dry signal or incomplete run invalidates the comparison. Keep failed runs separate. Never silently replace a slow run.

## Protocol 2

The defaults took about 15 minutes for 23 products on the M2 Pro. Use them unchanged for a comparable catalog screen. The design follows [Steinberg's processing interface](https://steinbergmedia.github.io/vst3_doc/vstinterfaces/classSteinberg_1_1Vst_1_1IAudioProcessor.html), [JUCE's processor contract](https://docs.juce.com/master/classjuce_1_1AudioProcessor.html) and [Google Benchmark's guidance on interleaving repetitions](https://github.com/google/benchmark/blob/main/docs/random_interleaving.md). Workload selection and measurement windows are studio conventions.

- One process per trial. Three rounds, each containing every product and an empty-host control at 64 and 256 frames, shuffled independently with a seeded generator (2027). The manifest records the actual order. Compare the control for overhead and scheduling noise. Leave the observed values intact.
- Stereo float32, 48 kHz, 120 BPM, 4/4. Use VST3 realtime mode and the plug-in's live quality. Select zero-based factory program 1 via the host. Prime with one stopped silent block. Wait until the plug-in is idle, run two seconds of active warm-up, then capture four seconds of continuous playback. Round each window up to a whole number of blocks. No preset changes or automation during timing.
- Schedule the worker on absolute Mach deadlines with user-interactive QoS while the main thread pumps messages. The host builds the block's input and MIDI before the deadline. Read the thread CPU clock immediately outside the two wall-clock reads that bracket JUCE's `processBlock`. Save output and timings to preallocated arrays. Validate samples, hash and serialize only after playback. Plug-in code and JUCE's VST3 adapter are inside the measurement.
- This is paced playback in a headless host. Core Audio's device callback, real-time OS scheduling, a DAW graph, GUI/GPU work, multi-instance contention, preset browsing and offline bounce are outside the experiment. A late finish is a warning in this schedule. It cannot establish that someone would hear a dropout.

### Stimulus

[run.py](run.py) binds every catalog product to one role. [probe.cpp](probe.cpp) uses [the studio's deterministic test signal](../../modules/core/include/hba/core/test_signals.h) and sample-offset MIDI on channel 1 at velocity 0.85. The transport starts at sample zero. Warm-up is continuous with the recorded passage.

| Role | Signal |
|---|---|
| bass | MIDI 29, 29, 32, 36 on successive beats. Each sounds for 7/8 of one beat. |
| chord | MIDI 53, 56, 60, 67 together every two beats, held for 1¾ beats. |
| audition | MIDI 36, 38, 39, 42, 46, 43, 37, 40, 41 in order, one key per beat: the notes of Kindred's nine pads, which play Hatflux's kit too. |
| kick, snare | Kick Stencil on 36, Strike Body's main hit on 60. One hit per beat with a quarter-beat gate. |
| sequence | Cutline's own pattern driven by the playing transport. |
| mix | Stereo bass, kick, snare and hats. No sidechain. |
| sidechain | Phase Weld receives the mix with a separate stereo drum key. |
| midi-fx | Prism Vein and Hitglide receive the mix plus the chord pattern. |

Build Kindred with `-DKD_STUDIO_KIT="/absolute/path/Kindred Studio"` for this test. Its factory kits are recipes that draw their pads from the open map, and with no editor open that map is the 512-file studio set. The runner checks for `Cutline/Snare 18 · Dry.wav` in the bundle. Allow the initial analysis to finish before comparing cached playback across builds.

Probe a particular sound with `--program` (index in `presets/programs.txt`). Use `--role` for a different compatible stimulus on one product. Hold both constant across a comparison. Different performances exercise different work, so a ranking is a list of places to investigate. It does not compare equal polyphony or establish a worst case.

### Waiting until the plug-in is idle

A program can start work on another thread. Subprint renders its print on a worker when a program asks for one, and its engine plays the print from whichever block comes after it lands. Protocol 1 started playback 50 ms after the program change, so the render raced the worker: three launches of Subprint's Lo-Strata Cavern gave three different fingerprints, with RMS from 0.239 to 0.260, and its CPU figures partly measured an engine without a print.

Protocol 2 waits until the process is idle. After selecting the program the host pumps messages in 20 ms slices. A slice is quiet when the process used under 2 ms of CPU and no other thread was runnable at all five samples, 5 ms apart. macOS reports a thread waiting for a core as running, so a worker starved on a loaded machine still counts. An idle thread woken for a moment does not stay runnable for a whole slice. After ten quiet slices in a row, whatever the worker published is waiting for the first warm-up block. The host knows nothing of the product: it reads only process CPU time and Mach thread states. If the plug-in is still working after 12 s the trial fails.

Measured on the M4 Mac Studio on 12 December 2026, while other sessions compiled (load average 100–240). With protocol 1, 14 of Subprint's 40 factory presets rendered differently on a second launch. With protocol 2 none did, and every product rendered its program 1 identically on both launches. Their median wait was 0.25 s, the 200 ms of quiet plus the first slices, and none took longer than 0.47 s. Subprint's presets without a print took 0.24–0.31 s, and those with one took 0.36–1.7 s. Protocol 1 spent 0.05 s here, so the 156 plug-in trials of a default screen take about half a minute longer.

Each plug-in trace records `settle_ms`, the time from the end of program selection until playback could start. `run.py` stops after its last trial when a build's renders differ across repetitions, naming the product and block size. The traces stay for diagnosis. Keep at least two repetitions so the check has something to compare. Work that starts only after playback begins, or after 200 ms of silence, is outside the wait. The repetition check catches it when it changes the sound.

### Waiting for a generated asset

The idle wait already lets a render started by the program finish. To also require that asset and record its fingerprint, choose a unique, stable top-level XML child in the plug-in's session. For Subprint's Velvet Horizon, use `Print`.

```sh
"$probe" "$plugins/Subprint.vst3" bass 48000 64 1 --check --wait-for-state-child Print
python3 research/performance/run.py subprint --probe "$probe" --vst3-dir "$plugins" \
  --output build/subprint-ready --wait-for-state-child Print --repeats 6
python3 research/performance/report.py build/subprint-ready --view trials
```

The option applies to every selected plug-in and both builds with `--candidate-dir`. The empty host stays unchanged. After program selection, the host polls the session on the message thread with transport stopped, allowing 20 ms of dispatch between reads for up to 12 seconds. It requires exactly one direct child with the case-sensitive tag, then processes one extra silent stopped block before warm-up. A timeout, duplicate, disappearance or change by the final session read invalidates the run.

The manifest records `state_child`. Gated traces and reports also give `prime_blocks` and `state_child_fnv64`, the 16-digit FNV-1a hash of JUCE's single-line UTF-8 serialization of that child without the XML header. Summaries and pairs require a stable fingerprint per workload. Check the audio fingerprints too. The tag shows that the processor has published state. It does not timestamp the worker or prove when the engine first uses it.

Compare only runs with the same setting. Session reads can increase the process memory high-water mark. Leave the option off to reproduce the default catalog screen.

### Reading the measurements

Each gzip JSON stores active blocks in order as `[wall_ns, thread_cpu_ns, start_lateness_ns, midi_event_count]`. The first active block has index 0. Time from transport start is `(warmup_blocks + index) * block / rate` seconds. The budget is `block / rate` seconds, or 1.333 ms at 64 frames and 5.333 ms at 256 frames, both at 48 kHz.

| Field | Meaning |
|---|---|
| cpu_pct | Sum of callback thread CPU divided by audio duration, as a percentage of one core. Includes clock overhead. |
| process_pct | CPU time of all host threads, including workers, message dispatch, input handling and instrumentation, divided by audio duration. Can exceed 100%. |
| process_instructions, process_cycles | Process-wide counter differences between the warm and end snapshots, when both advance. Includes host work. Compare only equal-length runs on the same machine. Use these to investigate changes in work when CPU time varies with scheduling or clock speed. Callback timing still determines whether the block met its deadline. |
| wall_pct, p50_pct … p999_pct | Mean and nearest-rank percentiles of elapsed callback time as a percentage of the block budget. With 750 observations p99.9 is the maximum. |
| p99_cpu_pct, max_cpu_pct | Thread CPU tail and maximum on the same scale. A long wall time with low CPU can include preemption or waiting. |
| overruns, cpu_overruns | Number of callbacks whose elapsed time or thread CPU respectively exceeded the full budget. |
| late_finishes | Callbacks ending after their scheduled deadline, including start delay and backlog. These counts overlap overruns. |
| worst_* | Index, CPU share, start delay in µs and MIDI event count of the longest elapsed callback. The first wins a tie. |
| footprint_mib, prepared_mib | [macOS physical footprint](https://github.com/apple-oss-distributions/xnu/blob/main/bsd/sys/resource.h) at playback end or after preparation minus the pre-scan host reading. Includes first load, host adapter and process overhead. |
| peak_mib, rss_mib, growth_mib | Process lifetime footprint high-water through playback minus starting footprint, resident byte delta, and footprint change from warm-up end to playback end. MiB is 2²⁰ bytes. |
| settle_ms | Milliseconds from the end of program selection until the plug-in was idle, including the final 200 ms of quiet slices. The empty host has none. |
| output_fnv64, outputs | FNV-1a of active planar float PCM in native byte order, and distinct fingerprints across repetitions, which `run.py` requires to be one per build. RMS and peak are linear, full scale 1. |
| load1 | System one-minute load average at trial start, recorded for context. |

[report.py](report.py) reconstructs the result from the manifest and traces without loading a plug-in. The summary takes medians of per-run costs and percentiles, keeps the maximum of maxima, and sums counts. Inspect the run range. Callbacks next to each other are correlated, so they are not independent trials. The events view includes every block over budget on either clock. Inspect the matched same-block CPU, lateness and events before attributing a spike to DSP.

If a spectral engine processes a frame every 1,024 samples, try `python3 research/performance/report.py build/reference --hop 1024`. This splits each trial by whether the block ends on the proposed boundary, counting both the priming and warm-up blocks. Choose the hop from the source before checking another repetition. Compare median thread CPU on and off that boundary, including the empty host. This test assumes an aligned counter starting at preparation and a hop divisible by, and larger than, each block size. A transport reset or multiple processing stages can change the phase.

The manifest includes OS build, hardware, executable hashes and the checkout used to run the tool. For installed binaries also record their actual release source or build revision. Keep raw runs in an ignored build directory. Publish only measurements and provenance, never plug-in binaries, personal paths or session data.

## Testing an optimization

Use two directories of locally built bundles. For a deterministic, sound-preserving change, run a comparison like this.

```sh
python3 research/performance/run.py resolvent tract-form --probe "$probe" \
  --vst3-dir build/ref --candidate-dir build/candidate --output build/paired --blocks 64 --repeats 6
python3 research/performance/report.py build/paired --view pairs > build/paired.csv
python3 research/performance/report.py build/paired --view pairs --hop 1024
python3 research/performance/report.py build/paired --view trials > build/paired-trials.csv
```

In each round the host runs the two builds consecutively for each workload. The first round of each two-round group randomizes which build goes first. The second reverses that choice. Use even repeat counts for exact balance. Each round includes one independent empty host per block size. A is the reference, B the candidate (marked `@candidate`). Identical executable hashes stop the run so a stale build cannot measure itself.

The pairs report checks order, workload, quality, latency, fingerprint and levels across repetitions. A mismatch stops that report. The individual trials remain available for diagnosis. Positive numbers mean savings. CPU and hop savings are percentages of the reference cost within each pair, calculated as `100 × (1 − B / A)`. Footprint savings are `A − B` in MiB. Read the hop columns only for products with that known hop. Report the median of **pair differences**, the range and how often the candidate improved. Dividing two column medians answers a different question.

### Checks before accepting a change

1. Pick a reproducible high-cost sound or callback location. Profile a separate run with Instruments Time Profiler or macOS `sample`. Exclude profiler runs from timing. Check the time distribution and stacks before changing an algorithm.
2. Build the reference and candidate from known revisions with the same compiler, architecture, optimization, LTO and dependencies. Keep the same probe, machine, sample rate, transport, block size, stimulus, preset and quality. Set a useful effect size and a primary metric in advance.
3. Run paired, interleaved A/B trials with randomized or balanced order. Use longer windows for rare spikes. Report paired deltas and an interval based on independent pairs. Repeat inconclusive signals. The three-run catalog screen alone cannot establish a speedup or bound a rare failure rate.
4. Require stable latency and signal behavior. For deterministic, bit-preserving work compare exact PCM against the reference and add a product regression test. A fingerprint is a quick screen. If it varies, `run.py` stops: establish why, use a controlled seed or render a repeatable fixture, and check null residuals, spectrum, level, transients and listening as appropriate. Never waive a difference because CPU fell.
5. Rerun product engine and plug-in tests, nonblocking compilation and Linux RealtimeSanitizer. Check other rates, block boundaries, multiple active voices and tails. Verify the result in a DAW with the editor open and closed. Use longer soaks and multiple instances to investigate leaks or incremental memory. Keep timing thresholds off shared CI runners.
