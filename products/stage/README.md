# Stage

Visuals played by a track. Describe a scene in words, and Claude writes it. Then play it from your DAW like an instrument: notes choose scenes, and the sound, MIDI and Motion move eight controls that each scene names for itself.

In development: built and tested in CI, released nowhere. [A product's stage](../../factory/release/README.md#a-products-stage) says what each stage means.

## The three parts

| Part | What it is | Where it goes |
| --- | --- | --- |
| **Stage** (`plugin/`) | An instrument that makes no sound. It sends its track's notes, eight scene controls and, from its sidechain, what the track sounds like. | One on each track that plays the picture |
| **Stage Sound** (`sound/`) | An effect that passes the song through bit for bit and sends it on. | Last on the main track, where a host puts no instrument |
| **Stage Screen** (`app/`) | An Electron app that draws the scenes, records takes, exports video and has Claude write new scenes. | Open beside the DAW |

`core/`, `engine/` and `ui/` are the plug-in's own, on the [shared platform](../../AGENTS.md).

## Playing it in Live

1. Open Stage Screen. Every plug-in finds it by itself, within a second.
2. Put **Stage** on a MIDI track. A new one takes the lowest layer no other Stage plays; its Track page changes that. Each note plays the scene on its pad (68 pads per layer, C3 to G8), and two overlapping notes cut from one scene to the next.
3. Put another **Stage** on a MIDI track that gets your drum notes, and set it to **Drums**. Kick 36, snare 38 and hat 42 become hits every scene can follow.
4. Put **Stage Sound** last on the main track, so scenes hear the whole song and takes keep its sound.
5. To let one part move one layer, choose its track as that Stage's sidechain. Carry **Low**, **Bright** or **Pitch** onto a knob.

## What Stage hears

The ear (`engine/include/st/ear.h`) reads the sidechain about every 11 ms, on the audio thread. Everything is 0 to 1 and is both a source in the matrix and part of what scenes receive.

| Source | What it is |
| --- | --- |
| Level, Low, Mid, High | Loudness, whole and in three bands with splits you set: 0 at -36 dBFS, 1 at a full-scale sine |
| Onset | 1 at an attack, then falling |
| Bright | The spectral centroid, from 100 Hz to 10 kHz |
| Noise | The spectral flatness: 0 a pure tone, 1 white noise |
| Pitch | The note heard, 30 Hz to 1.2 kHz, held through silence |

Loudness and flatness are the two measures Mitcheltree, Tan and Reiss use to read hidden modulation on real synthesizer sounds ([Modulation Discovery with Differentiable Digital Signal Processing](https://arxiv.org/abs/2510.06204), WASPAA 2025). Their method needs a sound on its own, which a plug-in on one track has.

## What the plug-ins send

One way only: nothing comes back into a plug-in. The Screen listens on two TCP ports of this computer's loopback address and writes them, with a token, to `hub.json` in its data folder: `~/Library/Application Support/Stage Screen` on macOS, `%APPDATA%/Stage Screen` on Windows, `~/.config/Stage Screen` on Linux. Each plug-in connects to `127.0.0.1` and nowhere else. A repo rule holds `plugin/src/ScreenLink.cpp` to that.

The first port takes one JSON line for each audio block:

| Field | Meaning |
| --- | --- |
| `token`, `id` | The token from `hub.json`, always first, then this instance: 32 random hex digits |
| `role` | 0 drums, 1 to 4 a layer, 5 the song (Stage Sound) |
| `us` | The wall clock at the start of the block, in microseconds since the Unix epoch |
| `ppq`, `bpm`, `playing`, `sig` | The host's position in quarter notes, tempo, transport and time signature |
| `level` | The RMS of the block's sound |
| `frame` | The block's first sample in the sound stream. Only with sound |
| `knobs` | The eight scene controls as played, 0 to 1. At 0.5 each is where the scene set it |
| `notes` | Note events since the last line: `[on, note, channel, velocity, ppq, us]` |
| `held` | Every note held now: `[note, channel, ppq]`. A note that is not among them is over, whatever was lost on the way |
| `hear` | Only on a line with a new analysis frame: `low`, `mid`, `high`, `onset`, `bright`, `noise`, `pitch` (a MIDI note, or null), `bands` (8) and `spectrum` (64, evenly spaced in pitch from 30 Hz to 16 kHz; 0 is -72 dBFS) |

The second port takes the sound of an instance that has any: a header line, `{"token":…,"id":…,"sound":{"channels":2,"frame":0,"rate":48000.0}}`, then raw interleaved 32-bit floats. `frame` counts from the instance's first sample, so a stream that begins past the end of the one before it says how much was lost. A take keeps that much silence.

## The Stage Screen

- **Everything a person owns is plain files** in `~/Music/Stage`: `library/`, `sets/`, `takes/`, `exports/`.
- **A scene is one HTML file.** `app/skill/SCENE.md` is the contract the model writes to: musical time, drum hits, the song's sound, the layer's own sound, declared controls, and three.js with a helper for 3D.
- **Every scene is checked before it is kept.** It is played against a drum pattern it has not seen. It must follow the hits, look the same twice and throw no error, and the model sees the frames.
- **Scenes cannot reach the app or the network.** They run on an origin of their own with no bridge, may import only the modules Stage serves, and every request that is not Stage's own is cancelled. No name is looked up for them, and no permission (a microphone, a camera) is granted.
- **A take replays exactly.** It keeps every line the plug-ins sent, the sound and the set as it was, so an export draws the same pictures at any size and frame rate. An export reads and writes in pieces, so a take can be as long as the disk has room for. One take is recorded at a time: recording again finishes the one before it, and so does closing the Screen. If the disk fills, the take ends there, keeps what was written, and the window says so.
- **One bad file spoils nothing else.** A scene, set or take that cannot be read is listed as that and left as it is. In a set, a scene that does not load, or has not finished after eight seconds, plays as an empty one, a Cut or Look that is missing or does not compile gives way to the built-in one, and the window says which file and why. An export is not made with a stand-in: if the take shows a scene, Cut or Look that did not load, it stops before it starts and names the file. A bad file the take never shows does not stop it. An export can be stopped at any time, even one caught in a scene that never finishes a frame, and leaves the last video of that name as it was. If the set last open cannot be read, the Screen opens another.
- **The picture comes back.** When the computer wakes, or the graphics processor is reset, the Screen loads the picture again. If that keeps happening it waits longer each time.
- **One Stage Screen is open at a time.** Opening a second brings the first to the front.

### Claude

Scenes are written by Claude Opus 5.6 or Sonnet 5.6, chosen beside the prompt. Sign in either way:

- `ant auth login`, or set `ANTHROPIC_API_KEY`, before opening the app (ant CLI: https://platform.claude.com/docs/en/cli-sdks-libraries/cli/quickstart).
- Or paste an API key in the menu beside the prompt. It is encrypted with the system's key store, goes only to Anthropic, and is never shown to a page.

Usage is billed to that Anthropic account.

## Building

```sh
cd products/stage
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev
```

To install the plug-ins into `~/Library/Audio/Plug-Ins` on macOS, configure with `-DST_INSTALL_PLUGIN=ON`.

```sh
cd products/stage/app
npm install
npm run dev        # the app, with hot reload
npm start          # the app, built
npm test           # unit tests
npm run scenes     # every starter scene through the app's own checks
npm run typecheck
npm run boundary   # a hostile scene tries to reach the main process
npm run lasts      # the graphics process dies, the computer wakes, a scene never ends, the page is reloaded, a take is very long
npm run faults     # files missing or broken, scenes that never end: what stops an export and what does not
HOST=../build/dev/tests/stage-host npm run e2e   # the real app, played by the real plug-ins
```

CI runs the type check, the unit tests, the build and `npm run boundary` when anything under `app/` changes. Its runners have no graphics card, so it sets `STAGE_SOFTWARE=1`, which draws with Chromium's own renderer. That is too slow for `npm run e2e`, `npm run lasts`, `npm run faults` and `npm run scenes`: run those on a Mac before you change how the picture is made.

`stage-host [seconds] [bpm] [blockSize]` is a stand-in DAW: three tracks with Stage and one with Stage Sound, at real-time pace. `STAGE_HOME` keeps the app away from `~/Music/Stage`, and `STAGE_DATA` away from its data folder.

`tools/build_presets.py` holds the factory bank. `st-render --preset P.json --out W.csv` writes what a preset does to the eight controls over the studio's test material.

## Not decided or built yet

- How Stage Sound and the Stage Screen reach people. A product's installers hold one plug-in, so a release needs that settled first; `test_release.py` fails until it is.
- More than two layers in a set, and a Cut or a Look for each layer.
- Packaging, signing and updating the Stage Screen, and running it on Windows and Linux.
- An AAX of Stage Sound.

## Licence

PolyForm-Noncommercial-1.0.0. See [LICENSE](LICENSE).
