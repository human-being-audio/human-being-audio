# Shearline

Shearline is a twelve-voice additive synthesizer in development at Human Being Audio. Two oscillators each have up to 128 harmonics. The first two harmonics stay centred while three groups of higher harmonics can beat at independent rates.

## Play

Start on **Night Ferry** and hold a low F for a full bar. The three ribbons show the movement of harmonics 3–7, 8–20 and 21–128. Drag a ribbon horizontally to change the number of beats per bar. Drag up to bring that group forward. The wheel adjusts the beat count.

- On the **Partials** display, drag horizontally for **Shear** and vertically for **Split**. At full Split, Shear bends time within the bar and all three clocks meet again on the downbeat. At zero Split the beat comes from free detuning in cents. Hover a bar to read its combined A + B harmonic weight before filtering, relative to a weight of one. The ribbons assume a phase-aligned free partner. The live bars include its actual drift and pitch-dependent band limiting.
- **Timing** maps Shear across and Split up. The shaded regions show where each pair loses at least half its power a quarter into the bar, relative to a pair in phase. The three numbers show the change in dB at the handle. This uses the same aligned free partner as the ribbons.
- **A Shape**, **B Shape**, **Cutoff 1** and **Drive** stay within reach as you edit other pages. The two traces in the header sample the stereo output. The L/R number is correlation over the last block.
- Open **Shaper** and drag the curve vertically to change Drive. The brighter line shows the selected static transfer between −1 and +1. The fine lines are reference curves at 10% intervals. Clean bypasses Drive.
- **Vowel** adds a stereo formant return to the filtered voices before Space. The Sub Anchor stays out of this path. Drag the response up for Mix. The cyan line shows full Mix and the orange line shows the combined gain. Move the pad horizontally through A, E, I, O and U, or up to narrow the formants. Try routing Slide to Vowel and pressure to Vowel focus.
- Try **Triptych** for chords. Shift-click **Touch** or use the wheel over it to select a note, minor seventh, major seventh or ninth. Enable Touch to listen while pressing the stage. **Hold** sustains the audition independently of incoming MIDI. Click it again to release.
- In **Oscillators**, drag the dot to move both spectra between sine, saw, hollow and bell. Use **Filter 1** and **Filter 2** to see the lead voice's cutoff including its envelope. **Space** shows the direct echo pattern before diffusion and damping.
- Choose a root and chord above the partials. **Hold** plays them hands-free. Scroll the root by semitones, or Shift-scroll by octaves. Middle C is C4. Changing the root or chord while holding replaces the notes. These are audition settings for the current editor.
- Hover over **WAV** to prepare a file, then drag it to an audio track when ready. Select 1, 2 or 4 bars of the same note or chord at the host tempo and meter. Exports allow up to 120 seconds before release and another 30 seconds for the tail. Use the host's render for a whole performance or a longer tail.

## SEQ and ARP

Start the transport and hold one note on a downbeat for **SEQ**. Motion 1 moves pitch, Motion 2 shapes accents and gaps, and Motion 3 colours the phrase. Try Slipstream and Sour Hour on MIDI 41, Vapour Trail and Fog Signal on 53.

For the built-in **Arpeggiator**, open **ARP** and choose Up, Down, Pendulum or Played. Hold a chord or one key across several octaves. Pendulum turns without repeating the endpoints. The first note starts immediately. The rate follows the host tempo, including triplet and dotted divisions. Seeking or looping starts the pattern over. Drag across the display for Gate, sampled at each attack. The bars show the MIDI pitches and how long the keys stay down before release. The preview uses Cmaj9 until you play.

Paint **Velocity** below the pitch display. Drag to the floor for a rest, up to the line for the played velocity or above it to accent a step, up to 125% and capped at full velocity. A rest still advances the pitch. Choose **Steps** independently of the chord length. Try **Fire Escape** and hold a four-note chord against its seven-step rhythm. **Glass Lung** uses five steps, **Kinetic** thirteen and **Snowmelt** sixteen.

**3 + 3 + 2** and **Skip** lay down rhythms. **Rotate** and **Reverse** edit the active steps. **Reset** restores sixteen steps at the played velocity. One Undo takes back a whole stroke.

**Latch** keeps a MIDI chord going when you lift your hands. Play a new chord to replace it. Turn Latch off, stop the transport or send All Notes Off to release it. The sustain pedal holds the input keys independently of each step’s gate. Touch audition uses its own Hold button and plays the whole chord into the arpeggiator, even in Mono.

For the four original **ARP** voices, select the sound and drop its matching [four-bar MIDI clip](midi/) on the instrument track. A held chord alone plays as a chord. You can edit the notes or put a MIDI arpeggiator before Shearline.

| Sound | Key | Suggested BPM | Feel |
| --- | --- | ---: | --- |
| [Hailstone](midi/29-hailstone.mid) | C minor | 132 | Glass plucks in groups of 3, 3 and 2 |
| [Sub Rosa](midi/30-sub-rosa.mid) | F minor | 172 | Swung acid bass |
| [Nightjar](midi/31-nightjar.mid) | D minor | 144 | Eighth-note triplets |
| [Afterglow](midi/32-afterglow.mid) | C minor | 164 | Liquid eighths with pickups |

## Check the engine

From this directory, configure and test using the shared native presets. The engine build includes the offline renderer.

```sh
cmake --preset engine -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset engine
ctest --preset engine
python3 tools/assign_macros.py --check
build/engine/tools/sn-render --preset presets/01-night-ferry.json --phrase bass --bpm 172 --seconds 4 --out /tmp/night-ferry.wav
```

Use the dev preset for the plug-in and editor. Set `-DSN_INSTALL_PLUGIN=OFF` when testing alongside an installed build.
