# Product principles

We should be able to hear why a Human Being Audio product exists in a few bars, one scene or a single pass through a mix.

## Rule Zero

**Invent first. Engineer meticulously. Make it worth hearing.**

Originality is the reason a product exists. Quality is the standard to which we build it. We build for **anyone who works by ear**, including producers, musicians, composers, sound designers, mix and mastering engineers, and the people who make film, television, games and podcasts sound right. If an excellent solution already exists, we must show why they need ours.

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

Coding agents let us build more versions of an idea. Take bigger risks, listen closely and throw good work away when the simpler version plays better. Keep the discoveries that make someone want to write another part.

## Where originality begins

> What can I do in this track, cue or mix that I could not do before? If I could already do it, what gets substantially better?

### Start with the strongest alternative

Name who it is for, the moment in their work and the compromise they face. Survey commercial, open-source and experimental work, including emerging formats. Try the closest HBA product, the strongest outside alternative and a practical DAW rack. Distinguish what you tested from what you read. Give each a fair setup. Record what came close, including anything the other tool did better. A gap in our search is never evidence of a world first.

### Give them a new move or a decisive improvement

**A new behaviour.** Familiar oscillators, filters, modulators, shapers and effects can make an original instrument when the way they interact changes what a player can perform. Remove the proposed coupling. If the phrase still works just as well, look elsewhere for the idea.

Try substituting the nearest equivalent. If swapping a filter or oscillator recreates a neighbour and leaves the same playing experience, treat the idea as a variation. If the swap destroys a useful gesture, demonstrate exactly what was lost.

**A decisive improvement.** State the claim, the baseline and the cost you will accept before building. Turning a fragile stack of automation into one repeatable live gesture can qualify. Test it on a second phrase and ask a player to perform the change, undo it and do it again. For example, can they bring out the snare’s pitched tail on beat four while leaving the attack and ghost notes alone?

### Turn research into a playing test

Start with a studio question, a hardware observation or a result from a recent paper. Credit the source. Reproduce the useful part beside the simplest credible alternative. Change one thing and listen in a track. Keep the failed examples. Early on, put a playable prototype in the hands of the people it is for and try it on unfamiliar material.

For example, [Coriander Pines’ DAFx paper on diode VCAs](https://www.dafx.de/paper-archive/2025/DAFx25_paper_44.pdf) describes distortion that changes with both input and gain. Could a ghost note and an accent have different grain even after level matching? Compare the model with a clean VCA followed by a fixed saturator. If the simpler patch gives the same control and feel, use it.

### Decide what the idea deserves

If a preset solves the problem, make a great preset. A better gesture may belong in an existing product. A capability that benefits the whole range belongs in the shared platform. Build a separate product when players can keep finding new uses for its central idea. Keep unresolved questions in research. Drop ideas that fail the comparison.

For a new product or major feature, use the [one-page brief](HBA-Product-Brief.md) in the ticket or design discussion before implementation. Name the smallest test that could change the decision. Keep fixes to existing products focused on the problem at hand.

## Hear the difference at the source

> Take away the polish. Then take away the invention. Which change costs the music its identity?

Voice the engine until a single note, a dry hit or a modest turn of a control makes the idea clear. Bypass optional sweetening and keep processing intrinsic to the voice. For an effect, compare the input, the defining process alone and the finished patch at matched levels. For a utility, show what stays intact alongside the correction. For a composition tool, give the musician an editable result they can use in the next bar.

[Play the 20-second listening test](HBA-Listening-Test.wav). Each passage lasts four seconds. Compare within each group. These examples isolate a mechanism. Musical preference and market originality remain open questions.

### Tract Form / Can one held note speak?

Start with [Mouthprint](https://github.com/human-being-audio/human-being-audio/blob/a195f101ceaed20d1958076250c38c71228ab052/products/tract-form/presets/00-mouthprint.json), MIDI note 41 at 172 BPM. The formant sequence moves Jaw, Tongue, Breath and Level. Listen for a rhythm you could answer with a drum part.

- **00 s** · Fseq depth at zero. Ensemble, phaser and echo are off.
- **04 s** · Restore Fseq to 91%. The same note plays with all three effects off.
- **08 s** · Keep Fseq. Restore the factory ensemble setting and raise the Space macro to 75%.

Would you build a track around the middle pass? If the last pass is the only one you want to keep, find out whether the voice needs work or the space is part of the composition.

### Resolvent / Can an echo change the harmony?

A [published approach to pitch interpolation](https://arxiv.org/abs/1906.06763) informs [Resolvent’s partial mover](https://github.com/human-being-audio/human-being-audio/tree/a195f101ceaed20d1958076250c38c71228ab052/products/continuum). Here the mover sits inside the feedback loop. Keep the delay running and change only Resolve.

- **12 s** · Resolve at zero. The strongest peak stays near 440 Hz on each repeat.
- **16 s** · Resolve at 80%. The peak moves from 440 through about 401 and 394 Hz toward 392 Hz.

Try a chord change under the tail. Does the new line make you want to leave a gap for it? Bypassing the entire delay would erase the very thing we set out to judge.

**Render notes** · HBA engine renderers at [a195f101c](https://github.com/human-being-audio/human-being-audio/commit/a195f101ceaed20d1958076250c38c71228ab052), stereo 48 kHz. Each group is matched within 0.1 LU by fixed gain. Resolvent uses a synthetic A4 pluck and a variant of Resolving Dub at 180 BPM. G minor 7, Morph 0%, Reach 3 semitones, Echo 85%, Feedback 70%, Echo Tilt -2 dB. Peaks use the mono sum 40 to 310 ms into each repeat.

## Earn the price when the session reopens

Keep the source public and the finished software affordable. Even someone who can build it from source should be glad to pay for the voicing, testing, signed builds, updates and support. Maintain free and paid releases with the same care.

Make a clear promise at each [product stage](../factory/release/README.md#a-products-stage).

- **Development.** Apply production standards from the first prototype. Test continuously and keep builds internal.
- **Experiment.** Offer it free. Say what may change or break and whether it is supported. Protect the audio thread and the player’s work.
- **Release.** Preserve old sessions and automation. Verify installation, recall and every advertised format. Document limits, external services and costs.
- **Retirement.** Keep the final release available through the archive and reserve its identity so an old session can never load an unrelated product in its place.

Use [Design](DESIGN.md) to put the idea under the player’s hands, [Engineering](ENGINEERING.md) to substantiate the claims and [Security](SECURITY.md) to protect the work people entrust to us.
