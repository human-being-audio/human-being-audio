# Kindred

Kindred listens to every sound in your folders at 48 kHz and lays them out on a map by how they sound, so a kick sits among kicks and a dusty snare beside its cousins. Pin one and hear its eight nearest neighbours. Put any sound on one of nine pads, play them from MIDI or the step pattern, and move every pad's region, speed, envelope and engine from the studio's modulation matrix, its Motion lanes and its eight macros. A kit is a preset: a factory kit is a recipe that draws its sounds from your own map.

The release uses your own audio. Choose a sample folder before playing the factory kits.

## Drag audio from Ableton Live 12

Drag one audio clip by its title from Session or Arrangement onto an unlocked pad or the waveform on its **Sample** page. You can also drag a file from Live's browser. To load a file from the keyboard, tab to **Load sample** on the Sample page and press Return. Check the source name before releasing. Kindred loads up to the first 30 seconds and auditions the pad once the new sound is ready. Undo restores the previous assignment.

In Live 12.4.17 on macOS, a clip drag gives the VST3 the original audio file, even for a short cut. To keep a trim, warp or pitch edit, **save the Set first**, select the range in Arrangement, choose [Consolidate](https://www.ableton.com/en/manual/arrangement-view/#consolidating-clips) (Cmd+J on Mac, Ctrl+J on Windows) and drag the resulting clip. Consolidate creates a new file before track effects. Keep it with the project because Kindred recalls samples by reference. If selecting the audio track hides Kindred, turn off **Settings → Plug-Ins → Auto-Hide Plug-In Windows** in Live.

## Kits are presets

- **A factory kit is a recipe.** It carries every parameter, the matrix's routes, the Motion lanes, the eight macros and their names, the pattern with its two variations and chain, and each pad's family (kick, snare, clap, closed hat, open hat and tom, then three Flex pads that each name any family). It names no sound. When it loads, each pad draws a sound of its family from the open map, and the same map and kit draw the same sounds, after an undo, A/B or a reopened project too. A locked pad keeps its sound, or stays empty if it had none, with every value of its own (its region, envelope, engine and the engine's rows, level, tune, choke and bus) and the routes that reach them: a load changes only the kit-wide values, the pattern and the other pads. A Flex pad whose family the map has nothing of draws from Percussion, then from a drum family no other Flex pad holds, then from any family, so only an empty map leaves a pad empty. With no map open, a recipe's pads wait for one. The library marks a recipe **Recipe**.
- **A saved kit names its sounds** by the SHA-256 of their audio, with a record of the file each came from. Loading it finds each sound in the open map, else from its record. A sound found in neither leaves its pad silent: nothing is put in its place, and a notice names it. The library marks such a kit **N missing** before you load it.
- A new instance opens on **Init**: every parameter at its default and every pad drawn from the map. The host's program list is the factory kits in `presets/programs.txt`'s order.
- `tools/build_kits.py` writes the factory kits, and `tools/assign_macros.py` their macros on the studio's shared rules (`factory/macros_lib.py`). The macros are not audited by render: no renderer reads a kit, and a recipe has no sounds until a map opens.

## Everything moves

- Automate each pad, engine, bus and Motion lane directly, or move several controls together with a macro. Every continuous parameter, 318 of them, is a destination of the matrix: loop points, Speed (time stretch in Granular, Additive and Spectral, a tape in Classic), every engine's controls, the envelopes, pan, the bus levels and the kit's Tune and Speed. The sources are the four Motion lanes, each pad's velocity, a random value per hit and its envelope, the mod wheel and the eight macros.
- A pad's mode, engine, choke group, bus, reverse, mute and solo are choices a kit sets and the session keeps.

## MIDI

MIDI always plays the nine pads: a drum rack must not change what a key plays by which page is showing. Hear the pin and its neighbours by clicking them.

| Pad | MIDI note | Initial bus |
| --- | ---: | --- |
| Kick | 36 | Body |
| Snare | 38 | Body |
| Clap | 39 | Body |
| Closed hat | 42 | Air |
| Open hat | 46 | Air |
| Tom | 43 | Body |
| Flex 1 | 37 | Body |
| Flex 2 | 40 | Body |
| Flex 3 | 41 | Body |

## Play the pads with MPE

On any pad's **Sample** tab, switch **MPE** on beside **Load sample**. The setting follows the whole session across kit changes. The notes above stay put. Hold two different pads on channels 2 and 3, bend one and press the other. Channel 1 moves all MIDI pads together. A second strike of the same pad takes it over, so use different pads for overlapping tones. Pattern hits and pad previews keep their own voices.

- **Bend** defaults to ±48 semitones per member and ±2 on channel 1. Set the range with RPN 0. Combined kit tuning, pad tuning and bend stop at ±48 semitones.
- **Pressure** rounds a hit's peaks. On Granular it thickens and widens the grains, on Spectral it blurs the spectrum, and on Additive it steadies the partials. Channel pressure and poly aftertouch both work.
- **Slide** (CC74, centre 64) shades a Classic hit from soft to bright. On Granular, slide up to read further into the sound in shorter grains and down for longer grains nearer the start. On Spectral and Additive, slide shifts the formants while the note stays in tune. Additive also changes the balance between odd and even partials.
- **Lift** faster to shorten a Gate or Loop release, down to one quarter of its set time. CC64 holds the released sound in place until both its own pedal and the channel 1 pedal are up. One shots play through.

Try **Glass Current** with a sustained pad on Flex 1 (37), piano on Flex 2 (40) and harp on Flex 3 (41). Hold 37 and scrub it while sliding the piano in the opposite direction. Lift the harp quickly to shorten its tail. **Pressure Breaks** leaves those same keys free over a 172 BPM break. Bend the tape bass on 37, slide over a sliced drum hit on 40 to roll its grains and answer on 41 with the pitched stab. Both factory recipes draw from your own map. Drag a sound onto any empty pad.

With MPE on, CC 120 and 123 stop the sending member's MIDI pads, or all MIDI pads from channel 1. With MPE off, they stop every pad. Pan balances the stereo channels. Leave headroom for overlapping hits: there is no limiter or saturation on the sum. When the host reports offline rendering, only MIDI plays: the pattern, pad presses and the map's previews stay out of the bounce.

## The pattern and the host

Play arms the pattern; Play again disarms it. Nothing starts it on its own, so it never plays over your MIDI clips unasked. With **Follow host** on and a host that reports its position:

- Armed, the pattern sounds while the host's transport runs, at the host's tempo and locked to its position: sixteen steps to a bar of four quarter notes from the host's zero, each on the first sample at or after its place. A step already under way when the host starts or jumps is not played. A Swing that moves while the pattern plays moves the next step on that grid; a step it moves behind the host sounds at once.
- The host stopping silences it: what sounds releases, and the pattern waits for the host's next start, which places it again from the host's position. Hosts that send CC 120 or 123 at a stop leave it armed.
- Play while the host is stopped plays it at once on its own clock, until the host starts.

With Follow host off, or with no host position (the standalone app), an armed pattern plays on its own clock and ignores the host's transport. The macro bar reads PLAYING with the step and WITH HOST or FREE, ARMED WAITING FOR HOST, or STOPPED. The session keeps whether the pattern is armed, so a reopened project waits for the host as it did; a kit or preset does not carry it, and loading, rebuilding or emptying the kit leaves it as it is. A bypass lets every sounding pad go, so a pad held into it does not sound on after it.

## Engines

**Engine** chooses how a pad reads its file, live while the pad sounds. **Classic** is a tape: Speed and Tune move together, and a Speed of 0 stops the tape to silence. **Granular**, **Additive** and **Spectral** move through the file at Speed and sound at Tune apart from it, so a Speed of 0 freezes the sound. **Additive** resynthesises the file from up to 256 partials and its noise: a worker models the file once when its pad is first set to Additive, a few tenths of a second for a kit of one-shots, and a hit that starts before the model is made plays Classic to its end while the Engine tab shows Analysing. Prints, and a host's offline render, make the models before their first hit, so a bounce plays Additive from its first hit. **Granular** plays windowed grains from up to eight taps, each further behind the head and quieter, and Smooth lines each grain up with the sound it follows. **Spectral** reads the file as a phase vocoder, a frame of about 40 ms every quarter of one, that carries each partial's phase on, so a stretch or a freeze keeps the sound's pitch and level, and it reads each hit's attack as the file has it; Low and High keep a band, Comb, Sift, Blur and Fill reshape each frame, and Formant moves its shape. Speed runs from 0 to 400%, Tune two octaves either way, and the kit's own Tune and Speed add to and scale every pad's. A one shot whose Speed is 0 plays only while its key is held. A print, and the tail a host is told, last at most ten minutes, so a very slow one shot ends there. Audio is limited to the first 30 seconds per file: a longer file plays its first 30 seconds in every engine, and Additive's model covers all of them.

**One shot** plays the whole region, **Gate** plays while the note is held and stops at End, and **Loop** plays from Start, then repeats from Loop to End while the note is held, crossfading at the seam by Fade.

Every picture of a pad's file draws it as it lies. **Reverse** plays it from Start toward the file's beginning, so a reversed pad's Start, Loop and End, the part it plays, its head and its grains sit where they read on the file, Start to the right of End, and a handle still sets the point it is named for. The Engine tab draws what sounds at the pad's Tune: Granular's grains as much of the file as each reads at that pitch, in the window its Taper chooses, wrapped into a loop as the engine wraps them, each grain sounding now whole from where it began with a stem at the gain it sounds at, and a tap the voice's budget thins dimmer by as much as it thins, with the word thinned beside the readout; Additive's partials and Spectral's measured spectrum at the frequencies they sound, where Low and High act, with Sift reading each frame after the band, Comb and Formant as the engine does.

## Sound maps

A map is one or more folders, analysed once and saved locally. It takes its folder's name; where a map already has that name, the folder above it is added, "Drums (Pack B)", then a number. Open a saved map and it reopens from local storage; refresh it to take in added, removed and changed files. Scanning runs in the background, and cancelling it leaves the open map as it was. Mapping a folder again takes in what it holds now and reuses the analysis already done for the files that have not changed; a folder that is away is mapped from the list saved when it was last read. If the saved data is damaged or missing, a notice offers **Rebuild**, which analyses every file in the map's folders again. Removing a map keeps the original audio and its analysis files. A kit stays playable when you change maps: a pad keeps its sound, and a pad's Show in Map needs its exact sample on the open map. Identical audio appears once. Classification is an estimate, and a recording longer than 30 seconds has a 30-second preview.

**Offline** means Kindred cannot reach any of the map's folders. **Partly offline** means it can still reach some of them. Open **Maps** to see which folders are away. The editor checks folder availability in the background every four seconds. A cross on the map or in the list means the source folder is offline. Its saved waveform can still be shown, and sounds already in memory can still play.

A silent pad keeps its name. **Unavailable** means the file could not be loaded. Reconnect the volume or restore the original, then choose **Retry** or right-click the pad and choose **Retry Samples**. Kindred keeps the other pads and checks the files again without remapping. **Missing** means Kindred has no local reference for the sound. Open a map containing the same audio. If you moved files inside a map, choose **Map again** in Maps.

Maps store metadata, waveform summaries and model features locally. The current kit and a limited number of recently heard sounds remain decoded in memory. Kindred does not collect project audio. For session recall keep the original folders reachable and allow the kit to finish preparing before playback or export.

## Level matching

**Match hits** starts on. Each sound plays at a level set by the pad it occupies, so a new sound sits where the one it replaced sat. A worker measures stereo energy from the onset for up to one second, giving the first 250 ms full weight, and a peak ceiling can reduce the correction. Turned off, each pad plays its sound at the map's own gain. Undo, Redo and session recall include it. Matching leaves room for loud attacks and often lowers the overall level; edits and overlapping hits can still peak above full scale.

## Boundaries for further work

- The library retains the 48 kHz v16 classifier and fingerprints from Preview 06. Named maps reuse the same feature blocks. One-shot scores are kept separately under OneShots23, keyed by recording digest. Single-folder indexes use k23-01. A future model changes the ranked lists, never the audio thread. Keep the classifier identity in the index key. A kit recalls its sounds by digest, without embedding audio or rerunning selection.
- Browser prepares whole kits on a dedicated worker. Each pad's file is decoded once at the device rate. Tune, Speed, Reverse and the region play live and are never rendered in. The processor borrows immutable samples through a four-slot exchange. Allocation and ownership changes stay off the audio thread. Unchanged pads keep ringing across a swap.
- Closing waits for each worker's current step, never its whole job. A scan, an audition, a kit's build and an export stop after the file they are reading, at most 30 seconds of audio decoded and measured. Additive's analysis stops after a frame, and a print after a block. A read from a volume that stops answering, a network share dropped or a disk unplugged mid-read, blocks inside the system's own read, which nothing can interrupt: closing then waits until the system gives up on it.
- MIDI, pad presses and the pattern have independent voices: each gets one retriggerable voice per pad with a short outgoing fade. The processor splits blocks at MIDI timestamps. Stopping the pattern leaves held MIDI notes alone.
- Pads feed two stereo buses, Body and Air, each with its own level, and both feed the output. A future insert belongs after a bus sums its pads and before its level. Prepare all processors and buffers outside playback, and measure bypass alignment, latency, tails and gain at matched loudness before adding filters or saturation.
- Kindred exposes ten stereo outputs: `Output` (Main) plus one stereo aux bus per pad (`Kick`, `Snare`, `Clap`, `Closed hat`, `Open hat`, `Tom`, `Flex 1`, `Flex 2`, `Flex 3`), all enabled by default. Choose each pad's destination with **Output** on its Sample tab. The session keeps it, and loading a kit leaves it alone. Pads routed to an aux bus keep their Body/Air and master Output levels, so summing all ten stereo buses matches an all-Main mix, and live switches crossfade over 3 ms. Any pad routed to a disabled aux bus falls back to Main. The standalone app has the Main output alone, so every pad plays there. Browser audition previews stay on Main, and exported WAVs, of a pad or the beat, are mixed through Main whatever each pad's Output, with the kit's Output level at 0 dB.
- Classic reads the file through a Blackman–Harris windowed sinc, with copies an octave apart prepared on the worker for reads faster than the file. It is flat to 18 kHz at 48 kHz and keeps a tone that would fold back below −60 dB. Round a loop, what its kernel takes past End is the loop's start, read through the shared reader's seam kernel, so a loop that ends between frames is as seamless as the file: a tone of whole cycles round one is as clean as Classic's read of it with no loop, or under −110 dB where that read is exact, at any Fade, forward or reversed. The other engines sit behind one seam: the pad's cell moves the head, wraps the loop, fades the region's ends and plays the envelope, levels and pan, and the engine only turns the file at that head and pitch into samples. No engine reads past End, Classic included: near it a read takes finer octaves, which hold nothing from past it. All run on the audio thread, and a pad's print plays the pad through a sampler of its own, the matrix included, so a print is the pad's first hit sample for sample. Each of the 27 voices keeps its own Granular, Additive and Spectral engine, made for the host's rate when it prepares and made again only when that rate changes: about 29 MiB an instance at 48 kHz, 31 MiB at 96 kHz and 35 MiB at 192 kHz, about half of it Spectral's, the same at every rate, and a print's sampler as much again while it plays. On an M4 Max nine pads looping at 48 kHz take, of each 512-sample block, about 4% on Classic, 5% on Granular, 5% on Additive and 11% on Spectral, and about 8% for Classic, 11% for Granular and 29% for Spectral with every effect up, reading near End at +36 semitones. Granular keeps each voice to a budget: nine stereo pads at their costliest, Density 10 with eight taps and the shortest grains near End at +36 semitones, take about 37% of the block at 48 kHz (42% at the 99th percentile) and about half at 192 kHz (55% at the 99th percentile and 63% in the costliest block), because a voice whose grains would cost more lays fewer from its quietest taps. Prints, exports and a host's offline render wait for nothing, so they lay every grain at every rate. Additive's model is kept with the pad's clip, up to 810 KiB for each second of stereo audio. Each hit's grains and its Random come from the pad and its count of hits, which starts again when the host's transport or the pattern starts and when the sampler is restarted or takes a bank, so an exported beat is the live one hit for hit.
- Granular reads a hit's attack as the file has it, but tap copies a few milliseconds apart do not quite add up to the file: a broadband hit peaks within 1.6 dB of the file at 44.1 and 48 kHz and within 2.6 dB at 192 kHz, and between 3.8 dB under and 3.2 dB over it at 88.2, 96 and 176.4 kHz.
- With eight taps in step, the sound between hits is 3.5 dB louder than the file by design, while each hit peaks at the file's level.
- At 192 kHz, nine pads each with eight taps at Spacing 0.05 and 250 ms grains, tuned up three octaves and all struck in the same block, need more than that block: about 100 to 106% of it on an M4 Max. The costliest block after it takes 53 to 58%.
- RealtimeSanitizer runs only on Linux, in CI. Its walk through the engines should reach their newest paths: a loop seam between frames in every engine and a ping-pong turn in each shared engine (Kindred's pads have no ping-pong mode), Granular's budget both live and lifted, taps that have not started yet, an attack measured at a hit's start, at a crossing and for a tap that joins a hit, and more than four hits in flight.

## Model and audio inventory

Kindred analyses audio locally at 48 kHz. It does not upload, train on or copy a collection into a project. Keep the original files and the local index available when opening a project. A kit stores each pad's sound by the SHA-256 of its audio, with a record of where it was, beside its locks, settings, routes and pattern. A missing source leaves its pad silent. If you move a file within a map, refresh the map to match it by content.

| Component | Frozen input | Purpose |
| --- | --- | --- |
| KDM6 base | v13 networks, preference and classifiers | Timbre, pitched instruments and initial decisions |
| Contact and voice | v15 projections | Articulation and instrument matching |
| Drum roles | v16 ensemble, seeds 16001–16003 | Seven-way refinement trained on 46,214 examples with 162 validation examples |
| Kit selector | v22.1 | GM role ranking, locks and replacements |
| Isolation gate | v23.2 | Full-file score for automatic one-shot selection, trained separately on 12,531 examples |

The last two components live in the native source. Their version numbers do not identify the KDM file. Training sets overlap across experiments. Counts describe the individual runs and should never be added to claim unique sounds. Selection can miss long tails and mistake an isolated phrase for a single hit. A manual pin bypasses the gate. The development benchmarks include exposed calibration panels and do not establish a competitive lead.

The checked-in model is 13,554,556 bytes with SHA-256 `8a21c8b7e09faf8a724fc6e3d2a520910f222306b4d08b12a4ba3f9322a30273`. To repack it with the original frozen checkpoints, run `uv run tools/export_model.py "$RESEARCH_ROOT" /tmp/Kindred.kdm` and compare with `models/Kindred.kdm`. The exporter verifies both the source pins and the final bytes. The repository contains the inference data and code. Repacking requires the v13 models and runs, v15 native tensors and v16 role runs. Training audio, evaluation collections and the optional 512-sound Kindred Studio demonstration set are separate from the weights. A standard build can open a local folder without the demo set.

## Reproduce locally

From products/kindred on the development Mac, point KD_STUDIO_KIT at the original folder named Kindred Studio to build the 512-sound demonstration set into the app and plug-ins; a standard build opens your own folders without it. The editor's scripted sessions run as tests (`tests/ui/scripts`), and the `assertions` workflow plays them with Visage's assertions on.

```sh
studio="$HOME/Music/HBA Sample Research/v13/Kindred Studio"
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM" -DKD_INSTALL_PLUGIN=OFF -DKD_STUDIO_KIT="$studio"
cmake --build --preset dev
ctest --preset dev
build/dev/ui/kd-ui-snapshot --script tests/ui/scripts/browse.txt
CPM_SOURCE_CACHE="$HOME/.cache/CPM" cmake --workflow --preset assertions
```

The engine suite includes alias rejection under fractional tuning, exact loop period, amplitude segments, independent note ownership, stale banks, retriggers and muted starts, mid-note edits, moving seams, release timing and audition handoffs. The host suite covers MIDI offsets, kit recall, recipes and missing sounds, mouse triggers, the pattern armed and following a host's transport (locked to its position, silent when it stops, placed again where it starts, recalled armed), and every factory kit played at 44.1, 96 and 192 kHz in blocks of 0, 1, 7 and 333 samples. RealtimeSanitizer runs every engine test on Linux.
