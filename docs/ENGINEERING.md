# Engineering principles

The player should be able to trust the next block of audio, the next move of a control and the sound of a session opened years later. Decide which of those a change could affect and how to tell if it went wrong.

## The audio thread never waits

Every path through the audio callback, including bypass, must finish within its block budget. Bound the work. Allocate and prepare buffers before playback. Keep locks, allocation, deallocation, system calls and I/O off the audio thread. If a new sample is still being analysed, keep the last usable sound available. Publish a complete replacement without waiting for the worker.

Keep Clang’s `[[clang::nonblocking]]` checks and Linux RealtimeSanitizer on the real processing paths. Exercise the [processor](../modules/plugin-host/tests/RenderTests.cpp) as well as the engine. Try empty, short and uneven blocks, rate changes, held notes through bypass, transport jumps and reset. A pedal or note released during bypass must stay released when sound returns.

## The session outlives the implementation

Keep shipped plug-in identities and parameter IDs stable. Preserve the order of factory programs and [migrate saved names](../factory/release/test_released_names.py) when labels change. A better controller layout must leave existing automation playing the same move. On the shared Motion lanes, synchronised **Length** keeps its original `modNRate` key while free rate has [its own lane](Host-Automation.md#rules-for-maintaining-the-controls).

Load [sessions from earlier releases](../factory/release/fixtures/) through the processor. Check the restored state and listen or render where sound could change. Closing the editor must leave the processor’s undo history and A/B intact. Verify save, reopen, automation, bypass, reported latency, tails and bounce in each affected format. Compare playback with an offline render at equal quality under reproducible conditions. Explain intentional sound changes and give owners a way to preserve earlier work.

## Make the display tell the truth

Use the same model for the sound and its controls. Independently measure what comes out. [Diptych’s response tests](../products/diptych/tests/engine/TruthTests.cpp) compare the drawn filter circuit with the audio through each routing and check the meter against sample peaks. Comparing two calls to the drawing code would miss an error in the signal path.

## Measure the worst block

Set budgets for fidelity, latency, voices, sustained instance count and memory on named hardware. Include a 48 kHz, 64-sample run. Vary rates and buffer sizes. Record typical and worst callback times, missed deadlines, actual and reported delay, workload and build. Stress a busy DAW with automation and the editor open. Check heat on mobile.

In our [M2 Pro study](../research/performance/m2-pro/), the median CPU use across three runs of Key Lock on Resolvent (then Continuum) was 7.6% of one core at 64 samples. Two callbacks still exceeded the CPU budget. Measure multiple instances in a DAW before quoting a count.

Profile the expensive path on each architecture. When trying SIMD across voices, for example, compare the worst blocks and the resulting audio with the original. Spend the savings on audible detail or more playable instances. Make live and offline quality choices explicit, as in [u-he’s Diva](https://u-he.com/products/diva/). Never silently lower quality to meet a target.

## Share behaviour and keep the voice distinctive

Keep voicing, presets and product-specific timing with the product. Use the [shared modules](../modules/) for proven DSP primitives, gestures, state handling and host behaviour. Make behaviour changes opt-in per product unless the change is intended for the whole suite. Name the affected products and compare reference renders or replay the same gesture before and after the change. Test common behaviour once in the shared module and cover each product’s use of it in its own tests.

## Make the evidence reproducible

- **Measurement.** Record the [source, settings, build and reference](../research/README.md). Sweep for aliasing under modulation, check gain, phase and transients, stress feedback and null-test paths that should agree. Base tolerances on the claim.
- **Listening.** Match levels, align latency where appropriate and blind close calls. Listen solo, in context and under movement. An audio-capable agent can flag passages. Have someone the product is for try it in their DAW. Record what they could hear separately from what they preferred. [FabFilter’s phase lesson with Dan Worrall](https://www.fabfilter.com/learn/equalization/linear-phase-eq) pairs a technical trade-off with audible examples.
- **Uncertainty.** Identify hypotheses, untested hosts and hardware, and the smallest experiment that could settle an open question. Report scripted results and hands-on checks separately.

When a failure teaches us a rule, reproduce it on the old code and make the smallest lasting check at the point where it matters. Use a compiler check, a regression test or a [repository rule](../factory/quality/test_repo_rules.py) with an actionable failure message. Preserve the original guarantee when replacing a test.
