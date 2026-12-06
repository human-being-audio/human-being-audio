# Ligature

Ligature is a chord, bass, arp, melody and bridge MIDI plugin for producers who write on a loop. Write each section while it loops, then launch the next: Ligature plays a voice-led bridge between them, key changes included, timed so the new section lands on the phrase. By [Human Being Audio](https://humanbeingaudio.com).

## The window

Ligature is built on the studio's shared design system, so its furniture is where it is in every Human Being Audio instrument: the top bar (presets, Library, A/B, Undo, the built-in sound's meter), the stage, the deck of pages, and the macro bar.

- **The stage** is the song as it plays. The **song strip** across the top holds up to four sections (A to D) and the bridge between each pair, with a launch button on each section and a fire button on each bridge. Under it is the **score** of the section or bridge in focus: the **harmony lane** (each chord's name, Roman numeral and job: home, away, pull or colour, a pivot marked in a key change, and the tension line), then a **piano roll for each part** (Melody, Chords, Arp, Bass). The groove's accents, rests, fills and rolls sit on the ruler. Every note is drawn where, how high and how hard it is sent as MIDI, after swing, strum, length, octave and the modulation. Where that moves a note from where it was written, a faint outline marks the written place. The chords' voices are joined to the next chord's, and a held common tone is lit. Click a chord for its page, drag a chord's edge or its tension dot, click a part's name for its page, and click a melody, arp or bass note to pin it. Hover anything for what it is.
- **The deck** shows one page at a time. Each page has a plain sentence saying what it is for, its choices on the left, the picture in the middle (which is also the control), and its values on the right.
  - **Perform:** the built-in sound, the click, one-key chords and the instance's role, a Mood × Energy field (which mode the melody is written in, how open the voicings are), and the feel every part plays with: swing, strum, humanize and tempo.
  - **Section:** the key on a circle of fifths showing every section's key and the bridges between them (click a key to move the section there), the length, and the progression library.
  - **Bridge:** its route (Arrangement or Modulation, smooth to bold), its length, and what each part does in each quarter (play, build, fill, drop) under the bridge's chords in both keys.
  - **Harmony:** the selected chord's neighbourhood (the key's own chords nearest, then borrowed and secondary chords, then outside moves; click one to hear it take over), its voicing, colour and inversion, and its notes on a keyboard beside the chord before.
  - **Chords, Bass, Melody, Arp:** a part's style, register and rate; its notes as played, with velocity as a stem under each note (velocity and length are handles on its first note); its velocity, length, octave and density; mute, solo and keep; a new take at three boldnesses; and four other takes to click.
  - **Groove:** the cells for each sixteenth, the parts they act on, the kick pocket, and where the swing puts each sixteenth.
  - **Motion:** two modulators (shapes drawn on their own bars, synced to the host or restarting with each pass), the sixteen-route matrix and each route's response curve.

## Playing live, and the macros

Velocity, length and octave for each part, strum, swing and the Motion modulators are played live: the engine applies them to each note as it starts, so moving one never rewrites the song. These are what the **eight macros** (the host's first eight parameters, the first bank Push and Live show) and the **matrix** move. Sources are the macros, Motion 1 and 2, **Phrase** (rising across each pass of what plays), **Bridge** (the same, only while a bridge plays: builds that happen between sections) and **Random** (drawn from each note, the same every time). Routes are read at the note: a note takes its velocity, length and octave when it starts. Every factory song has its own eight macros.

## Live

- **Land**: Next bar, 2 bars or Phrase (4 bars). A launched section arrives on that grid.
- **Launch a section** and its bridge starts by itself, timed backwards from the landing. Launch late and the bridge is regenerated shorter so every part stays on the grid; a bridge longer than the Land grid starts on the next Land boundary and plays in full. Shift-launch skips the bridge.
- **Tap a bridge** to fire it under the same rule. **Hold** it and its first bar repeats, building, until you let go; then the rest of the bridge plays and lands.
- **Scene** parameter: automating it to A-D launches that section while the host plays.
- **MIDI notes C-1 to B-1** perform: C-1 to D#-1 launch sections A-D, E-1 to G-1 tap bridges 1-4, G#-1 to B-1 hold them.
- **One-key chords**: white keys C4 to B5 (MIDI 60-83, middle C = C4) play the seven chords of the key playing (chord on the chords part, its root on the bass part).
- **Played chords**: hold three or more notes elsewhere on the keyboard and Ligature names the chord, ready to drop into the selected slot.

## Bridges and key changes

A bridge takes one of two kinds of route, and plays at 1, 2, 4, 8 or 16 bars:

- **Modulation**: Cinematic Key Journey, then eight families from smooth to bold: common tone (when the keys share one), pivot chord (when one exists), backdoor, ii-V, Neapolitan, diminished pivot, hexatonic pole and stutter slam.
- **Arrangement**, which stays in the destination key: Middle-8 Journey, Breakdown → Build, Chromatic Descent, Pre-Chorus Lift, Strip-Back Break, Pedal Riser, Gospel Turnaround, Half-Time Breath and Solo Melodic Fill.

Both kinds are offered for every pair of sections: Arrangement first when the two keys are the same or relative, Modulation first otherwise. A route's chords are written in eight beats for 1- and 2-bar bridges and extended into longer progressions at 4 bars and up. Each part can Play, Build, Fill or Drop in each quarter of the bridge.

## In the DAW

Ligature follows the host's position every block, so loop braces, scrubbing and tempo changes keep it on the host's grid (a jump releases held notes and lands any bridge in flight). While the host is stopped, its own preview clock plays (the top bar reads PREVIEW instead of HOST).

- **Leader**: all parts on MIDI channels 1-4 (chords, bass, melody, arp).
- **Followers**: set Instance to Follow chords, bass, melody or arp, or load the smaller **Ligature Link** plugin (installed with Ligature, as an Audio Unit and VST3 on macOS and a VST3 on Windows and Linux), which takes the next free part by itself. A follower plays the leader's song and outputs one part on channel 1, so each part can sit on its own track. Use this in Ableton Live, where a track cannot filter another track's MIDI by channel. Leaders and followers pair up within a Link Group (A to D).
- In Logic, the Audio Unit is a MIDI FX.
- **Drag MIDI**: the focused section or bridge, the whole song, or the last performance (everything played since Play, bridges included), one track per part.

Ligature plays on its own, so you hear a song before you route it anywhere. **Sound** chooses the built-in sound: Studio (the default) plays chords and melody through Torus Glide, bass through Lineage and arp through Strike Body; Keys is a lighter synth. **Click** adds a quiet metronome (in Studio, a Datum kick and a Strike Body rim click). Set Sound to Off when your own instruments take the MIDI.

## Files

Songs are JSON with `"format": 2`: the sections, bridges and parts, the live values (`"play"`), the macros' names and routes (`"macroNames"`, `"modMatrix"`). The 44 factory songs are in `presets/`, their macros written by `tools/assign_macros.py`; saved songs go to `~/Music/Human Being Audio/Ligature/Presets`, and saved Motion shapes and favourites beside them. A Ligature 1 session opens on the default song.

## For developers

- `engine` preset: core, engine, studio voices, `lg-render` and their tests, no JUCE or Visage. `dev` preset: everything.
- `lg-render` renders a song to `.wav` (through the engine, with launches, holds and `--macro K=V`; `--studio` for the studio voices) or `.mid`. `lg-ui-snapshot` renders the editor to a PNG or drives it with a script (`tests/ui/scripts`, run as tests), with the real engine playing.
- What is drawn is what is sent: `lg::playNote` (`core/include/lg/perform.h`) turns a written note into the note sent; the engine and the editor both call it. `tests/PlayEngineTests.cpp` holds the engine's MIDI to it (to a sample, at any block size) and `tests/ui/UiTruthTests.cpp` holds the editor's score to the engine's MIDI.
- Design: [`research/ligature-2-design.html`](../../research/ligature-2-design.html) (Dossier 08).

```sh
cmake --preset engine && cmake --build --preset engine && ctest --preset engine
```

## License

`AGPL-3.0-or-later`. See [LICENSE](LICENSE).
