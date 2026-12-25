# Skewline

Giant-FFT group-delay manipulation and phase-scaling effect (`VST3`, `AU`, `CLAP`, `Standalone`) in development at Human Being Audio.

Use the field to move frequency bands earlier or later in a captured phrase. Pull a snare body ahead of its attack, stretch the arrival of upper harmonics, or reverse a phrase around Center. Start with Palindromic Break and use Sub Pivot to keep bass timing steady.

## Capture and playback

- Mix at zero monitors the incoming audio throughout. Before the first capture is ready, the input passes through. With Capture Length in bars, a loop of whole bars plays on as if there were no loop. Any other loop or locate drops the capture and starts another, and the input passes through until it is ready. Wet playback follows by one capture window. The host receives the processing latency separately, including an 80 ms worker reserve and the limiter delay at 44.1–192 kHz. Turning Limit off keeps that delay.
- Musical windows follow host position and meter. If a requested length exceeds FFT capacity, the engine halves it until it fits. Very short musical windows double to give the worker time. Fixed-time windows are capped at the available capacity. The field shows the actual duration and positions as fractions of the capture.
- Linear 2× pads the window and discards overflow. Circular 1× folds events across its seam. Sub Pivot leaves spectral timing unchanged up to the pivot and fades in displacement over the following octave. Set 20 Hz for full-band processing. Sub Mono narrows the lows. Crest Safe, output EQ and limiting can still affect levels.
- Freeze loops the last capture. A session stores the switch and settings. Reopening a frozen session captures the next audible window. Recapture replaces it with a new take. Unfreeze to restore rolling capture. While it rolls, Recapture restarts the current window from the press, and with Capture Length in bars that window still closes on the bar.
- A live worker polls for preallocated jobs. The engine schedules playback and spectral retuning by sample time. If the worker falls behind, the audio thread spreads a backup transform over the remaining reserve so the first wet sample stays on time. Offline rendering uses synchronous transforms. On Render selects the FFT capacity when the host prepares the plug-in for offline use. Hosts that change only the block mode retain the prepared capacity.
- The field shows predicted left-channel cluster arrivals and the continuous mid-channel delay curve. The phase card illustrates phase scaling with a reference pulse. All 16 Warp controls accept typed values. Flatten Curve is one Undo step.

## Research foundations
- **Ted Apel**, *"Group Delay Manipulation for Creative Sound Transformation with the Giant FFT"*, DAFx26 (MIT, September 2026) — peak segmentation, group-delay similarity clustering (`Cohesion`), temporal reordering (`Order`), amplitude-proportional unfolding (`Unfold`), and periodic log-frequency group-delay modulation (`Bounce`).
- **Vesa Välimäki, Roope Salmi, Stefan Bilbao, Sebastian J. Schlecht & David Zicarelli**, *"Zero-Phase Sound via Giant FFT"*, DAFx25 (Ancona, September 2025) and *"Phase-Scaling Effects Using Giant FFT"*, JAES 2026 — `Phase Scale` (`100%` identity, `0%` zero-phase palindrome, `0–100%` whisper diffusion, `>100%` transient expansion, `−100%` reversal).

## Building & Testing
```sh
cd products/skewline
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev --target sk-render
python3 -B tools/generate_presets.py
cmake --build --preset dev
ctest --preset dev
```

## Offline render & UI snapshot

The renderer trims processing latency and writes the monitored pass plus the final processed window and decay. Frozen renders have a bounded tail.
```sh
build/dev/tools/sk-render --preset presets/palindromic-break.json --out /tmp/palindrome.wav --dry-out /tmp/dry.wav
build/dev/ui/sk-ui-snapshot --script tests/ui/scripts/stage.txt presets/palindromic-break.json
```
