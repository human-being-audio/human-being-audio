# The HBA Product Standard

Human Being Audio / Studio credo and design principles / 15 December 2026

## Rule Zero

**Invent first. Engineer meticulously. Make it worth hearing.**

Originality is the reason a product exists. Quality is the standard to which we build it. We build for anyone who works by ear: producers, musicians, composers, sound designers, mix and mastering engineers, and the people who make film, television, games and podcasts sound right. If an excellent solution already exists, we must show why they need ours.

Every new product must make a substantial contribution in at least one dimension.

| Dimension | What they gain |
| --- | --- |
| Sonic | A distinctive sound or family of sounds that is difficult to achieve elsewhere. |
| Architectural | A new interaction between sources, shapers, filters or modulation that changes what can be played or shaped. |
| Scientific | A new use in sound for an original study or a creative application of published research. |
| Interaction | A new way to perform, manipulate sound or compose. |
| Engineering | A measured advance that makes a previously impractical audio task feasible. |

Look beyond familiar plug-in categories. Revisit overlooked techniques, explore acoustics, physics and mathematics, and prototype unlikely combinations. A longer feature list, a cosmetic redesign or a marginal speedup alone cannot justify a new product.

## Studio credo

> The first sound should make you reach for a knob before you reach for another plug-in.

Human Being Audio grew out of 25 years of making electronic music and writing software. Some of our best ideas start with an irritation halfway through a track. We can hear the part in our heads. We can almost get there with the tools we have. Then we spend the rest of the evening wiring things together.

That evening is what we want to give back to everyone who works by ear.

### Give them a new move

Build something they can play, hear or finish that was previously out of reach. Or take a familiar job and do it so much better that they would change how they work. A few bars, one scene or a single pass through the mix should explain why we built it.

### Make it sound good at the source

Voice the engine until a single note, a dry hit or a modest turn of the control makes the idea clear. Give it range, nuance and a wild edge. Leave room for whoever uses it to make it theirs.

### Experiment quickly. Choose carefully.

Coding agents let us build more versions of an idea. Take bigger risks, listen closely and throw good work away when the simpler version plays better. Keep the discoveries that make someone want to write another part.

### Earn the price when the session reopens

Keep the source open and the finished software affordable. Even someone who can build it from source should be glad to pay for the voicing, testing, signed builds, updates and support. They get to spend tonight on the sound, not the build.

---

## Where originality begins

> What can I do in this track, cue or mix that I could not do before? If I could already do it, what gets substantially better?

### Start with the strongest alternative

Name who it is for, the moment in their work and the compromise they face. Survey commercial, open-source and experimental work. Try the closest HBA product, the strongest outside alternative and a practical DAW rack. Distinguish what you tested from what you read. Give each a fair setup. Record what came close, including anything the other tool did better. A gap in our search is never evidence of a world first.

### Two ways to earn a place

**A new behaviour.** Familiar oscillators, filters, modulators, shapers and effects can make an original instrument when the way they interact changes what a player can perform. Remove the proposed coupling. If the phrase still works just as well, look elsewhere for the idea.

**Try a substitution.** Replace the distinguishing block with its closest equivalent. If swapping a filter or oscillator recreates a neighbour and leaves the same playing experience, treat the idea as a variation. If the swap destroys a useful gesture, demonstrate exactly what was lost.

**A decisive improvement.** State the claim, the baseline and the cost you will accept before building. Turning a fragile stack of automation into one repeatable live gesture can qualify. Test it on a second phrase and ask a player to perform the change, undo it and do it again. For example, can they bring out the snare’s pitched tail on beat four while leaving the attack and ghost notes alone?

### Turn research into a playing test

Start with a studio question, a hardware observation or a result from a recent paper. Credit the source. Reproduce the useful part beside the simplest credible alternative. Change one thing and listen in a track. Keep the failed examples. Early on, put a playable prototype in the hands of the people it is for and try it on unfamiliar material.

For example, [Coriander Pines’ DAFx paper on diode VCAs](https://www.dafx.de/paper-archive/2025/DAFx25_paper_44.pdf) describes distortion that changes with both input and gain. Could a ghost note and an accent have different grain even after level matching? Compare the model with a clean VCA followed by a fixed saturator. If the simpler patch gives the same control and feel, use it.

### Decide what the idea deserves

If a preset solves the problem, make a great preset. A better gesture may belong in an existing product. A capability that benefits the whole range belongs in the shared platform. Build a separate product when players can keep finding new uses for its central idea. Keep unresolved questions in research. Drop ideas that fail the comparison.

---

## Hear the difference at the source

> Take away the polish. Then take away the invention. Which change costs the music its identity?

**Companion audio** · [Play the 20-second listening test](HBA-Listening-Test.wav). Each passage lasts four seconds. Compare within each group. These are demonstrations of a mechanism. Musical preference and market originality remain open questions.

### Tract Form / Can one held note speak?

Start with [Mouthprint](https://github.com/human-being-audio/human-being-audio/blob/a195f101ceaed20d1958076250c38c71228ab052/products/tract-form/presets/00-mouthprint.json), MIDI note 41 at 172 BPM. The formant sequence moves Jaw, Tongue, Breath and Level. Listen for a rhythm you could answer with a drum part.

- **00 s** · Fseq depth at zero. Ensemble, phaser and echo are off.
- **04 s** · Restore Fseq to 91%. The same note plays with all three effects off.
- **08 s** · Keep Fseq. Restore the factory ensemble setting and raise the Space macro to 75%.

Would you build a track around the middle pass? If the last pass is the only one you want to keep, find out whether the voice needs work or the space is part of the composition.

### Continuum / Can an echo change the harmony?

A [published approach to pitch interpolation](https://arxiv.org/abs/1906.06763) informs [Continuum’s partial mover](https://github.com/human-being-audio/human-being-audio/tree/a195f101ceaed20d1958076250c38c71228ab052/products/continuum). Here the mover sits inside the feedback loop. Keep the delay running and change only Resolve.

- **12 s** · Resolve at zero. The strongest peak stays near 440 Hz on each repeat.
- **16 s** · Resolve at 80%. The peak moves from 440 through about 401 and 394 Hz toward 392 Hz.

Try a chord change under the tail. Does the new line make you want to leave a gap for it? Bypassing the entire delay would erase the very thing we set out to judge.

**Render notes** · HBA engine renderers at [a195f101c](https://github.com/human-being-audio/human-being-audio/commit/a195f101ceaed20d1958076250c38c71228ab052), stereo 48 kHz. Each group is matched within 0.1 LU by fixed gain. Continuum uses a synthetic A4 pluck and a variant of Resolving Dub at 180 BPM. G minor 7, Morph 0%, Reach 3 semitones, Echo 85%, Feedback 70%, Echo Tilt -2 dB. Peaks use the mono sum 40 to 310 ms into each repeat.

---

## Design for the hands

> Make the first gesture obvious. Leave years of depth behind it.

### Voice the core signal path

Listen before optional sweetening. Keep the parts that create the voice, including FM, resynthesis, a nonlinear feedback path or an integral waveshaper. For an effect, level-match the input, the defining process alone and the finished patch. For a utility, show what stays intact alongside the correction. For a composition tool, give the musician an editable result they can use in the next bar.

### Make a factory bank people remember

Start with a signature patch someone could recognise tomorrow. Include restrained mix-ready sounds, expressive performance patches, extremes and simple starting points that teach the engine. Audition at different velocities, pitches and tempos or on contrasting inputs. Remove near-duplicates. A good demo should still work when the player changes the notes.

Make Init worth playing. Audition each preset with optional effects bypassed, then step through the finished bank without moving the fader. Check adjacent sounds for surprising level changes and keep intentional dynamic contrasts.

Give every factory sound eight named, patch-specific macros with intentional matrix routing. Sweep them slowly and fast, alone and in pairs. Check the middle and both ends for dead spots or jumps. For example, a **Bite** control could shorten the attack, brighten the exciter and trim the level so the note gains teeth without jumping out of the mix.

### Put flagship depth behind the gesture

Voice each control like an instrument. Choose useful end stops and tune the taper for precision in the sensitive region. Sweep drive, resonance and feedback at several input levels. Check that an unintended volume boost never sells the change.

Make every musically meaningful continuous control a modulation destination. Provide free and synced LFOs, drawable multi-segment envelopes, retrigger and loop modes, bipolar depths, response curves, secondary scaling and a visible modulation matrix. Support automation, MIDI Learn, velocity, pressure, pitch, slide, MPE and useful sidechain sources. Survey leading instruments, effects and emerging formats for every brief. Return proven shared controls and host behaviours to the studio platform so the next product starts with them. Explain any exceptions.

### Let the player choose the surface

Design every product for desktop, MIDI hardware and an iPad app from day one. Sketch AUv3, iPhone and Duo-style foldable layouts alongside them. Try one expressive move with a knob, an XY pad and two fingers during playback. Keep playing controls clear of the fold. Release notes on interrupted touches. Include keyboard navigation and screen reader controls. Test the target hardware before claiming support.

[Nord Wave 2’s Morph controls](https://www.nordkeyboards.com/products/nord-wave-2/) are a useful reference for moving several parameters with one hand. The test for HBA is whether you can play a second phrase differently without opening a menu.

---

## What we have to prove

> Measure what changed. Listen for what matters. Let the ear decide what stays.

### Make a claim another person can check

Save the source, settings, build, comparison and result. Match levels, align latency where appropriate and blind close calls. Compare solo, in the mix and under movement. Separate audibility from preference. Use audio-capable agents to find suspect passages and propose variants. Record who heard what. Have someone it is built for try the build in their own DAW and record their judgment separately from automated results. Flag open questions.

Try to break the claim. Sweep for aliasing under modulation, measure phase and transients, check gain and stress feedback. Null-test paths that should agree. [Diptych’s response tests](https://github.com/human-being-audio/human-being-audio/blob/a195f101ceaed20d1958076250c38c71228ab052/products/diptych/tests/engine/TruthTests.cpp) compare the display model with the engine. [FabFilter’s phase lesson with Dan Worrall](https://www.fabfilter.com/learn/equalization/linear-phase-eq) pairs a technical trade-off with audible examples.

### Spend the hardware budget deliberately

Budget for latency, voices, sustained instance count, memory and fidelity on named machines. Compare actual and reported delay. Log typical and worst callback times, missed deadlines, sample rate and buffer size. Stress a busy DAW with automation and the editor open. Check heat on mobile.

In [HBA’s M2 Pro study](https://github.com/human-being-audio/human-being-audio/tree/a195f101ceaed20d1958076250c38c71228ab052/research/performance/m2-pro), Continuum’s Key Lock used 7.6% of one core (median of trial averages). Two callbacks still exceeded the 64-sample budget at 48 kHz. Test multiple instances in a DAW before quoting a count. Make live and offline quality choices explicit, as in [u-he’s Diva](https://u-he.com/products/diva/). Never silently lower quality.

Include a 48 kHz, 64-sample reference run. Compare across sample rates and block sizes, and check that a bounce matches playback at equal quality under reproducible conditions. Verify each technical claim against the DSP, including meters and response plots.

Profile the expensive path on each architecture. Try SIMD across voices, for example, then compare the output and the worst blocks. Spend the savings on audible detail or more playable instances.

### State the promise at every stage

**Development** · Apply production standards from the first prototype. Test continuously. Keep builds internal.

**Experiment** · Offer it free. Label what may change or break and say if it is unsupported. Protect the audio thread and the player’s work.

**Release** · Protect old sessions, presets, automation and parameter identities. Verify installation, recall, undo, A/B, bypass, bounce and every advertised format. Document limits, external services and costs. Maintain free and paid releases with the same care.

---

[Use the one-page HBA product brief and agent instructions](HBA-Product-Brief.md) to apply this standard.
