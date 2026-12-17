# Kindred sampler preview 08

## Try Preview 08

Open a saved map and listen to a few sounds. Kindred now checks and loads the local index in parallel, including the first set of Nearby matches. Existing maps need no rebuild. The original audio still has to be reachable for uncached playback.

Open **Kit → Pads** and press **Play beat**. Swap the kick, then the snare, or use **New kit**. In **Group levels**, switch between **Match hits** and **As previewed** while the beat plays. The selected pad’s **Trim** shows the correction in dB relative to Map playback. Compare the same kit with both settings before moving any faders.

- **Match hits** starts on for fresh kits. Each sound gets a level based on the pad it occupies. Repeated swaps use the same reference for that pad. A locked pad keeps its sound. The switch affects the whole kit, including locked pads. Undo, Redo and session recall include this switch.
- **As previewed** uses the Map gain. Older saved kits open this way to preserve their previous balance. Neither setting changes Map or Nearby playback, pad faders, velocity response, envelopes or group levels.
- Matching leaves room for loud attacks and often lowers the overall level. A worker measures stereo energy from the onset for up to one second, giving the first 250 ms full weight. A peak ceiling can reduce the correction. Edits and overlapping hits can still produce peaks above full scale. Leave headroom on the master.

## Explore the map

1. Open a large map. Each bright dot plays one actual sample. Pin one and zoom around it with the wheel or pinch. More dots appear without moving the original points. Search builds a fresh set of dots for the matches. The pin and its eight neighbours remain individually available on the right.
2. Pause over a dot before clicking. When the audio device is running, a short hover lets a worker fetch a small sound into memory. It stays silent until you listen. A click on a file still loading can use the same read. Fast passes, longer recordings and sounds already in the comparison bank skip prediction.
3. Open **Kit** and try **New kit** or **Swap**. Kindred checks for isolated hits before automatic selection. To play a loop or another sound of your choice, pin it and use **Use pin**.
4. If an older map offers **Check**, reconnect the originals and click it. Kindred verifies the strongest candidates for each role and works down the list as needed. This can reach the whole candidate pool in a folder full of loops. A regular **Refresh** also looks for new and changed files. Opening a saved map never starts the one-shot upgrade by itself.


## Sound maps

Click the **folder** beside search, or press **⌘O** in the standalone app. Pick a saved map and press **Open map**. Saved maps reopen from local storage. **Refresh** checks the source folders for additions, removals and files with changed sizes or modification times. Listening to an uncached sound still reads its original file.

- **New map** accepts one or more folders. You can also drop folders on the editor. Name your map and press **Build map**. If the folder has already been indexed, the map uses the last completed analysis. A parent folder already includes its subfolders.
- **Run in background** keeps indexing while you work. Click the folder again to see progress. **Cancel** leaves your active map intact. Start again with the same folders to reuse completed batches. Help → Reduce motion freezes the animation.
- Edit the name and select **Rename**. **Use folders** starts a new map from the selected sources. To remove a saved view, switch away from it first, then press **Remove** and **Confirm**. This retains the original audio and local analysis files.
- Click the sound count for library details. **Scan notes** lists missing or unreadable sounds and duplicate paths, 24 at a time. **Copy all** copies the full list including paths. Identical audio appears once. Names, loops and long recordings stay searchable. Classification is an estimate. A recording longer than 30 seconds has a 30-second preview.
- **Kit** stays playable when you change named maps. Roll, swap or pin from the new pool. **New kit** can fill empty unlocked pads when it finds a suitable sound. Switching maps alone preserves the kit. Undo works across maps. Nearby for a pad becomes available when its exact sample is on the current map.

Maps store metadata, waveform summaries and model features locally. The current kit and a limited number of recently heard sounds remain decoded in memory. This preview does not collect project audio. For session recall keep the original folders reachable and allow the kit to finish preparing before playback or export.

## Find your way around

**Map**, **Nearby** and **Kit** sit next to the Kindred logo. Tab shows a thin violet focus ring. Clicking a control clears it. Reduce motion in Help turns off pad transitions and the moving playhead. In Map, brighter patches show where sounds in the same family cluster. The glow and contour lines describe the whole library. Search brings matching dots forward. High contrast replaces the glow with a light rim on each match.

In **Nearby**, the pinned sample wraps clockwise from the top. Its rays show the same source peaks as the straight waveform on the right. Press the centre or its waveform to replay. Slide across the eight matches to listen and double-click one to pin it.

Each large **Kit** pad shows a low-to-high frequency profile of the indexed source. The back ridge shows the relative peaks of the classifier’s 96 bands. The front ridge shows the relative sustained profile. Each is scaled separately for comparison. The lines between them interpolate the two shapes. The small waveform below shows the source over time. Open **Sample** or **Envelope** to see the sound after your edits.

The envelope icon beside **Swap** opens that pad silently. Drag Level, Pan or Tune vertically or horizontally and click the number below its arc to type a value. In the beat display the six rows run from kick at the top to tom at the bottom, in pad order. The pattern is fixed. The moving column follows **Play beat**.

## Try the snare

Open **Kit**, press the snare and choose **Envelope**. Leave **Hear edits** lit. Click **Attack** above the waveform, then drag A slowly right. The first 50 ms fill the graph so you can soften the crack a little at a time. Hold Shift for finer movement. Click **Fit** and drag D down to thin out the body. The blue-grey shape is the tuned, time-adjusted sound. The pad colour shows the peaks after the envelope. The brighter centre measures stereo RMS over the same time bins. The view starts in **dB** to reveal quiet tails. Click **dB** to switch to linear amplitude. The white line always shows linear gain.

During a drag the value beside your pointer shows the actual position of the point. The inspector shows the requested settings, which may exceed the length of a short hit. While **Updating** is visible the waveform and meters show the last finished render of this view. The strip under the ruler shows where you are in the full envelope or trim. Drag it to pan when zoomed in.

**Hear edits** starts on in the standalone app. Enable it in each plug-in editor when you want to preview through a running host. With the beat stopped, the first movement that changes a point plays the pad. Short hits repeat every 312.5 ms. Late points get a preview around the change, and dragging either loop marker lets you hear the join even in One shot. Lift to end the gesture. Switch off **Hear edits** for quiet editing between hits. The switch only controls automatic previews.

Try **Play beat** or hold a MIDI note in Loop. Notes in progress follow the changes from the next audio block, with a 1 ms crossfade. They keep their place in the envelope. You hear the beat or the held note without added audition hits. For an attack that has already passed, listen to the next strike. When the host reports offline rendering, only MIDI plays. The internal beat, pad clicks, edit auditions and browser previews stay out of the bounce.

**Live edits.wav** captures three drags in the editor at 48 kHz. From the start the snare attack gets softer. At 2.5 seconds the sample start moves into the hit and back out. At 5 seconds a single held MIDI note loops as the sustain drops and returns. The three moves use the same level and velocity.

For an eight-second comparison, listen to **Time and shape.wav**. At 0, 2, 4 and 6 seconds you hear the same dry studio snare with its default settings, stretched to 165% at original pitch, down five semitones at original length and stretched to 165% with a six-point dip and return. Each note uses the same velocity and mixer gain. **Locked kick and snare.wav** changes the four supporting sounds halfway through a four-bar beat.

## Edit in the kit

- **Sample** shows the full rendered file. Drag A and B at the top to trim. Drag L1 and L2 below to resize the loop. When it fills the trim, shorten it first. Grab the teal area, its three-line grip or the lower teal strip in the overview to slide both ends together. Short loops lift the grip above the labels. The hand moves the loop and the horizontal arrows resize it. Shift gives one-tenth travel. A single drag is one undo step. End and Loop out are exclusive. The loop stays inside the trim. Enter precise millisecond values in the boxes. Markers follow the same fraction of the file when its length changes. Assigning a new sample resets its boundaries and keeps the pad shaping.
- **Loop** plays from A to L2 and returns to L1 while held. Seam requests up to 20 ms of crossfade using the audio before L1. The graph reports the available blend, limited by that lead-in and one quarter of the loop. With L1 at A there is no lead-in. For a rough seam move L1 later or align the endpoints at matching zero crossings. **Gate** releases at key up and stops at B. **One shot** runs independently of key up.
- **Engine** chooses how a pad reads its file, live while the pad sounds. **Classic** is a tape: Speed and Tune move together, and a Speed of 0 stops the tape to silence. **Granular**, **Additive** and **Spectral** move through the file at Speed and sound at Tune apart from it, so a Speed of 0 freezes the sound; until their own engines arrive all three play overlapping grains. Speed runs from 0 to 400%, Tune two octaves either way, and the kit's own Tune and Speed add to and scale every pad's. A one shot whose Speed is 0 plays only while its key is held. A print, and the tail a host is told, last at most ten minutes, so a very slow one shot ends there. Audio is limited to the first 30 seconds per file.
- **Envelope** starts its clock at A. Drag the A, H, D and R points or their labels. D sets both decay time and sustain level. R marks the start of the release. On short one-shots, attack takes priority and the remaining stages fit the available time. The inspector retains your requested settings. The graph shows the effective timing. Gate and Loop show a simulated key release. Your own note length decides the release in playback.
- **Multi** starts from the current envelope on first use. Double-click a segment to split it, drag a dot to set its time and level, and drag a diamond vertically to bend a slope. The numbered buttons select points even when several coincide. Time is the length of that segment. Bend runs from −100 to +100. Each of the 12 possible segments can last up to 10 seconds. The last point ends at zero. **Hold here** sets the sustain point in Gate or Loop. A one-shot travels through the curve until either the sample or the curve ends. AHDSR and Multi retain their own settings when you switch back and forth. Reset on Envelope clears both curves.
- **Precision** works in either view. Hold Shift while dragging on the graph for one-tenth sensitivity. Scroll over a detail to zoom around it, or use the plus and minus controls. When zoomed, drag the top of the strip below the ruler to pan. At 900 frames or fewer, the overview becomes signed left and right sample traces. At the closest zoom, dots mark individual frames.
- **Readouts** use the visible window, a full-velocity hit and the signal before the mixer. The shaped waveform includes the selected hit trim before pad and group faders. Peak is the highest absolute value in either channel. Energy change compares the sums of squared samples across both channels. Linear and dB share the same source and shaped reference peak. The dB view spans 60 dB. Envelope gain stays linear from 0 to 100%. A zoomed tail can look big while measuring very quiet.
- **Compatibility** keeps Preview 01 kits in Repitch with their original one-shot behaviour. Editing Release enables the new one-shot fade. Open a copy of older work if you intend to return to Preview 01. All standalone previews use the same Kindred preferences when launched normally.


## Make a kit

Open **Kit** and press **Play beat**. Use **New kit** to hear another set of sounds in the same 96 BPM groove. Lock your favourite pads to keep them while the others change. Volume, pan, tuning, duration, envelope, playback mode and routing stay with the pad. Each replacement starts with fresh trim, loop and seam settings. A different recording can still change the perceived balance.

**Swap** changes just one unlocked pad, including from Sample and Envelope. In the standalone with the beat stopped, it previews the replacement once it is ready. With the beat running, listen for its next strike. In a plug-in, play the pad or start the beat to hear it.

**Undo** and **Redo** recall up to 128 edits including whole kits, swaps, locks and mix changes. Drag back to the starting value to leave history intact. A fresh edit after Undo starts a new branch. Redo always restores the exact sounds. The picker tracks choices separately, so a fresh draw can explore other hits. History survives closing and reopening an editor on the same processor. Loading a session or restarting the app starts a fresh history. Switching between named maps preserves kit history.

The picker considers the whole map, including sounds hidden by a search. A separate v23.2 model checks up to 30 seconds of each candidate. A score below 0.34 or a missing score excludes it from automatic selection. The picker also skips some repeated attacks and sounds with strong peaks four seconds or more apart. A long ringing tom or cymbal may be skipped. Use **Use pin** to assign one directly. Neither check changes manual assignments, search, class labels or map coordinates. The native v22.1 policy blends file and library scores across all 17 classes. It only offers clips that win the requested role and meet its confidence threshold. Each cycle explores a shortlist of up to 20 kicks, 20 snares, 18 claps, 18 closed hats, 16 open hats and 20 toms. Strong scores are more likely, and close tonal copies are less likely. Empty pads and hits without suitable alternatives stay put. A loop can still be misclassified as a hit.

Press a pad to hear and edit it. **Nearby** pins that pad on the map and clears the search. Choose a replacement, return to **Kit** and select **Use pin**. Manual assignments can cross instrument classes. If the pin already occupies a pad, the button offers to trade the two sounds or move the pin to an empty pad. Both pads must be unlocked. **MIDI** switches between the kit and the pin plus eight neighbours. Opening your first kit selects kit MIDI. Browsing leaves that routing alone.

In standalone, **Space** toggles the beat, **N** draws another kit, **S** swaps the selected pad and **Esc** stops playback. Use **Cmd/Ctrl+Z** to undo and **Cmd/Ctrl+Shift+Z** to redo. Plug-in hosts retain their own shortcuts.

| Pad | MIDI note | Initial group |
| --- | ---: | --- |
| Kick | 36 | Body |
| Snare | 38 | Body |
| Clap | 39 | Air |
| Closed hat | 42 | Air |
| Open hat | 46 | Air |
| Tom | 43 | Body |

Pan balances the stereo channels. Leave headroom for overlapping hits. There is no limiter or saturation on the sum.

## Cache limits

At 2,500 sounds the map switches to a progressive overview. The renderer caches up to three layouts independently of the audio features. Nearby can reuse three unfiltered results on the same map revision, pin and listening mode. Search and Nearby continue to use all matching recordings regardless of zoom. Ties in Nearby are ordered by recording digest.

Prediction starts after 45 ms of steady hover and skips files above 4 seconds, 2 MiB or 262,144 frames. A single worker takes the latest request. Completed predictions use up to 16 entries or 8 MiB within the existing 512-entry, 64 MiB decoded cache. One entry and 2 MiB stay available for the next prediction. Loaded pads and the comparison bank have separate storage. An uncached sound still depends on the original drive or share.

## Boundaries for further work

- The library retains the 48 kHz v16 classifier and fingerprints from Preview 06. Named maps reuse the same feature blocks. One-shot scores are kept separately under OneShots23, keyed by recording digest. Single-folder indexes use k23-01. A future model changes the ranked lists, never the audio thread. Keep the classifier identity in the index key. Existing kits recall content by digest, without embedding audio or rerunning selection. An unavailable reference stays silent and is retained until deliberately replaced. The original folder must be present and previously opened on this machine.
- Browser prepares whole kits on a dedicated worker. Each pad's file is decoded once at the device rate. Tune, Speed, Reverse and the region play live and are never rendered in. The processor borrows immutable samples through a four-slot exchange. Allocation and ownership changes stay off the audio thread. Unchanged pads keep ringing across a swap.
- MIDI, pad presses and the preview clock have independent voices. Each source gets one retriggerable voice per pad with a short outgoing fade. Hats choke one another within a source. The processor splits blocks at MIDI timestamps. The preview clock runs independently of host transport. Stopping the beat leaves your held MIDI notes alone.
- Pad gain and balance feed two internal stereo groups through ramped sends. The groups feed the main output. A future insert belongs after a group sums its pads and before that group's output level. Prepare all processors and buffers outside playback. Measure bypass alignment, latency, tails and gain at matched loudness before adding filters or saturation. Only the existing master level is host-automatable. Kit edits are session state.
- Classic reads the file through a Blackman–Harris windowed sinc, with copies an octave apart prepared on the worker for reads faster than the file. It is flat to 18 kHz at 48 kHz and keeps a tone that would fold back below −60 dB. The other engines sit behind one seam: the pad's cell moves the head, wraps the loop, fades the region's ends and plays the envelope, levels and pan, and the engine only turns the file at that head and pitch into samples, never reading past End. All run on the audio thread, and a pad's print plays the pad through a sampler of its own, the matrix included, so a print is the pad's first hit sample for sample. Each hit's grains and its Random come from the pad and its count of hits, which starts again when the host's transport or the beat starts and when the sampler is restarted or takes a bank, so an exported beat is the live one hit for hit.
- The sample display uses per-bin peaks for the overview. A second worker runs the same voice as playback to measure the shaped waveform, including loop passes in Envelope. It never writes a replacement source file. Edits are reversible in kit history.

## Model and audio inventory

Kindred analyses audio locally at 48 kHz. It does not upload, train on or copy a collection into a project. Keep the original files and the local index available when opening a project. A kit stores hit identities, references, locks, routing, levels and playback edits. A missing source can leave its pad silent. If you move a file within a map, refresh the map to match it by content.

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

From products/kindred on the development Mac, point KD_STUDIO_KIT at the original folder named Kindred Studio. The optional demo command writes three WAV comparisons and editor snapshots. Use Kindred Studio and a fresh output path for this comparison. The harness checks all six pads for repeated hits, moves a loop, verifies eight rapid kit rolls and checks single-pad audition and history.

```sh
studio="$HOME/Music/HBA Sample Research/v13/Kindred Studio"
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM" -DKD_INSTALL_PLUGIN=OFF -DKD_STUDIO_KIT="$studio"
cmake --build build/dev -j8
ctest --test-dir build/dev -j4 --output-on-failure
build/dev/tests/kd-ui-snapshot "$studio" "$(mktemp -d)" --kit-demo
```

The engine suite includes alias rejection under fractional tuning, exact loop period, amplitude segments, independent note ownership, stale banks, retriggers and muted starts, mid-note edits, moving seams, release timing and audition handoffs. The host suite covers MIDI offsets and routing, kit recall, missing references, mouse triggers, closing the editor during a sustained note and the round trip to Nearby. Run the shared realtime-engine target with RealtimeSanitizer as well.
