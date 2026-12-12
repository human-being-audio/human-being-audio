# Instrument sessions

From the repository root, run `./film/series/instruments/render.sh` to build the offline host, print all 12 scores and check the results. To change only selected episodes, pass their slugs, for example `./film/series/instruments/render.sh tract-form vernier`. Use CMake 3.25+, Ninja, a C++20 toolchain and the film's Python 3.12 environment at `film/.venv` with `film/music/requirements.txt`.

Each print goes to `film/public/sessions/<slug>/music.wav` as 48 kHz, 24-bit stereo. The host and cached performances stay under `film/build/instruments`. The cache key covers the host binary, preset, notes, automation and any input audio. Run `.venv/bin/python series/instruments/test_scores.py` from `film/` to check existing prints. After an edit, rebuild that episode's narration mix and waveform data, then render the picture again.

## Changing the performance

- In `chapters.json`, the first three `source` values per episode select factory preset filenames without their extension. The fourth describes the ensemble. Keep the footage order, titles and detail lines consistent with the sound.
- In `parts.py`, notes are tuples of start beat, duration, MIDI pitch and velocity from 0 to 1. Automations use the same normalized 0–1 ranges as the host. Pass a constant, a list of values spaced evenly through a take, or explicit beat/value pairs. The C++ host uses the product's own conversion for each range and retains its modulation routes.
- `arrange.py` supplies the rhythm section and decides which performances take the foreground. The accompaniment kit uses new Datum and Strike Body prints. Tract Form plays bass behind the percussion episodes. The two extra bass parts for Valence and Catenary come from the featured instrument itself. Recoil takes a custom drum break as input. Torus Glide plays its pad on Drone Hold. Lineage prints Glass Freeze, stacks the print and plays it an octave down against its own core.
- `sound.py` handles host requests, mix processing, level and true peak control. `engine.cpp` links the local products directly. The audio performances were created separately from the Live footage, with fresh MIDI patterns, sound design and automation. No clips from the original treatments are in these scores.

## Timing

The common grid is 171.428571 BPM, 16,800 samples per beat and 42 frames per bar at 30 fps. Each piece opens with four bars of the arrangement, then gives the three patches eight bars each starting at bars 4, 12 and 20. The full arrangement returns at bar 28. The final four bars carry the last strike or chord into the spoken signature. All bars here are zero-based. In Live, align the WAV with 1.1.1 and turn Warp off.
