# Audio research

[The VST3 playback benchmark](performance/) measures callback CPU, block deadlines and process memory in a paced macOS host. It includes a catalog baseline and a protocol for testing changes.

[The gain study](gain/) is a working example that builds the Livecut Redux and Tract Form engines and drives them offline. Developers can run it without signing credentials or a DAW. CI compiles it in the factory job but does not run it.

[The iPad AUv3 probe](ipad-auv3-probe/) builds Diptych as an iOS AUv3 with its own editor, drawn by Visage through the studio's iOS backend, and runs it in the iPad simulator: in its container app and in a host, answering one finger. It changes no product and CI does not build it.

[ligature-2-design.html](ligature-2-design.html) is the redesign study of Ligature, a retired product whose code is at the `ligature/v2.2.2` tag; its image is in `ligature-2-assets/`.

For a new experiment, record the sonic question, stimulus, parameter settings, sample rates, block sizes and acceptance measurement next to the renderer. Retain the reference source commit and permitted provenance of any recorded audio. A product can consume a validated operation from `modules/dsp`; keep the original experiment reproducible and add the smallest regression test to the product's ordinary suite. Instrument-specific voicing, presets and effect-specific timing continue to live with their products.
