// Ligature's manual: its pages and every parameter, as products/ligature's code makes them
// (core/include/lg/params.h and perform.h, core/src, engine/src, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";

const manual: ProductManual = {
  intro: [
    "Ligature writes chords, bass, melody and an arp, and plays them as MIDI. A song is up to four sections, A to D, each looping while you work on it, with a bridge between each section and the next.",
    "Launch the next section and its bridge plays first: a chord route from one key to the other, timed backwards so the new section lands on the bar, the two bars or the phrase you choose. Every note on the screen is drawn where, how high and how hard it is sent.",
  ],
  quickStart: [
    "Insert Ligature on an instrument track. It opens on the factory song Neon Pivot and plays a built-in sound, so you hear it before you route it anywhere. In Logic it is a MIDI FX on the instrument’s track and makes no sound of its own.",
    "Press play in your host, or click the round play button at the top left of the stage to preview the section in focus at the song’s tempo.",
    "Click section A’s tile on the song strip. On the Section page, set its key and its length in bars, and click a progression in the list to write its chords.",
    "Click + at the end of the strip to add section B. A bridge joins each section to the next, and the last back to A.",
    "While A plays, click B’s round launch button. The bridge starts by itself and B lands on the Land grid, set beside the transport (Phrase lands on the next 4-bar line). Shift-click launches straight in, without the bridge.",
    "To play your own instruments, route Ligature’s MIDI output to them: chords on channel 1, bass on 2, melody on 3 and arp on 4. Then turn Built-in sound off on the Perform page.",
  ],
  layout: [
    "The window is the studio’s: the top bar, the stage, the deck of pages and the macro bar. Across the top of the stage are the transport (play, HOST, PREVIEW or STOPPED, the bar and beat, the tempo and what is about to happen, such as “B lands in 3”), Land, Follow and the source strip: Motion 1, Motion 2, Phrase, Bridge, Random and the matrix. Under them are the song strip, the MIDI corner and the score of the section or bridge in focus. Ligature opens at 1280 × 800, or smaller where the screen needs it (80 % on a 1366 × 768 laptop); the size at the top bar’s right end opens a menu from 70 % to 200 %, and the session keeps the size.",
    "The deck shows one page at a time, opened from the stage. The name over the score opens the Section or Bridge page, a chord or the Harmony header opens Harmony, a part’s lane opens its page, and the ruler opens Groove. A source’s chip opens its Motion page or the matrix, and the line at the macro bar’s right end (the chord playing and where a launch lands) opens Perform. In the library, each song’s strip shows where its notes sit, from E1 upward in steps of three semitones, weighted by length and velocity.",
    "Only the macros and the settings from Land to Link Group are host parameters. Every other value lives in the song: it is saved with the song and the session and undone with it. Velocity, length and octave for each part, Strum, Swing and the Motion modulators are played live: each note takes them as it starts, so moving one never rewrites the song, and these are what the macros and the matrix move. Style, density, register, rate, Humanize, Energy, Mood and voice leading write the parts again.",
  ],
  pages: [
    {
      title: "The song strip",
      body: [
        "The strip holds a tile for each section and a knot for each bridge between them. A tile shows its letter, name, key, length and chords; a knot shows its route and its key turn. Click a tile or a knot to bring it into focus, which turns Follow off; with Follow on, the stage moves to whatever plays. Double-click a tile to rename the section. Click + to add a section, up to four. Right-click a tile for Launch, Launch without the bridge, Rename and Remove section, or a knot for Fire and Show the bridge.",
        "A section’s round button launches it. Launch late and its bridge is written again shorter, so every part stays on the grid; a bridge longer than the Land grid starts on the next line of it and plays in full. Launching the section that is playing cancels a queued launch, and launching while a bridge plays sends that bridge to the new section instead. Only the next section round the ring has a bridge to it: launching any other goes straight in. Launching while nothing plays starts the preview there.",
        "A knot’s round button fires its bridge: tap it and the bridge starts on the Land grid. Hold it and the bridge starts on the next bar, its first bar repeating, louder after the first pass and with the arp an octave up, until you let go; then the rest plays and lands. Firing a bridge while another plays does nothing: let that one land first.",
        "The MIDI corner drags notes onto a track. Click it to choose this section or bridge, the whole song or the last performance (everything played since the transport started), and every part on a track of its own or one part only. When the host’s transport jumps (a loop, a scrub, a locate), Ligature lets go of every note and lands any bridge in flight.",
      ],
      sections: ["Perform"],
    },
    {
      title: "The score",
      body: [
        "The harmony lane shows each chord as long as it plays: its name, its numeral and its job (home, away, pull or colour), a pivot marked in a key change, and the tension line. Its header gives the key, two keys for a bridge, and how many semitones the voices move across the loop. Click a chord to select it and open Harmony; while nothing plays, it sounds. Drag the edge between two chords to move the change, in beats or with Shift in sixteenths. Drag a chord’s tension dot up or down and it becomes the nearest chord with that tension. Double-click a chord to split it, and right-click it for New chord here, Lock this chord, Split, Merge with the next, a new harmony at three boldnesses, and Lock the whole harmony.",
        "Under it are a piano roll for each part: Melody, Chords, Arp and Bass. Each note is drawn as it is sent, after swing, strum, length, octave and the routes; where that moves a note, a faint outline marks where it is written. Each chord’s voices are joined to the next chord’s, and a held common tone is lit. The groove’s cells sit on the ruler. A lane’s M and S mute and solo the part.",
        "Click a melody, arp or bass note to pin it: new takes grow round a pinned note. Right-click a lane for New take of bar n, Keep bar n (pin its notes), Let bar n change again, and Clear every pin in this part.",
      ],
    },
    {
      title: "Perform",
      body: [
        "The left column holds the built-in sound and the instance. Built-in sound plays the parts through Studio (Torus Glide for chords and melody, Lineage for bass, Strike Body for the arp) or Keys, a simpler synth. Ligature sends its MIDI either way. Click adds a metronome through that sound. One-key chords (C4 to B5) plays the key’s chords from your keyboard (see Playing from a keyboard). INSTANCE sets whether this Ligature leads or follows a part.",
        "The field in the middle is Mood across and Energy up. Mood is the mode the melody is written in: the bands name it, from darker on the left to brighter on the right, with the key’s own scale in the middle. Energy is how busy and how open: the bands up the side name the voicing every chord takes as you cross into them (Shell, Close, Drop 2, Open), and above the line at 55% every part is written busier and a little louder, below it sparser and softer.",
        "On the right are Swing, Strum, Humanize and Tempo. Nudge, Twist and Rewrite give every part a new idea at once: new chords for the section in focus (in a bridge, another route) unless the whole harmony is locked, and a new take for each part that is not kept, muted or Off.",
      ],
      sections: ["Perform"],
    },
    {
      title: "Section",
      body: [
        "KEY and Major or Minor set the section’s key, and BARS its length: 1, 2, 4, 8 or 16. The circle of fifths in the middle has the majors round the outside and their relative minors inside, every section’s key marked and the bridges drawn between them; click a key to move the section there, chords and pinned notes with it.",
        "Progressions lists chord progressions for the section’s mode; click one to write the section’s chords from it. New chords for this section writes them again at three boldnesses, Nudge, Twist or Rewrite, and keeps the chords you have kept. Tune from A (sections B to D) writes this section’s melody from section A’s motif, its rhythm and contour, pitched higher.",
        "Capture riff records a melody: click it, play the riff on your keyboard while the section plays, and click it again. The notes become the section’s melody, pinned, and the part is kept. Unless the whole harmony is locked, the chords are written again round the riff, and the bass, chords and arp take new takes round it.",
      ],
    },
    {
      title: "Bridge",
      body: [
        "ROUTE opens every route that fits the two keys, from smooth to bold, with dots for boldness out of five. Modulation routes change key: Cinematic Key Journey, Common tone (when the keys share one), Pivot chord (when one exists), Backdoor, ii-V, Neapolitan, Diminished pivot, Hexatonic pole and Stutter slam. Arrangement routes stay in the new key: Middle-8 Journey, Breakdown → Build, Chromatic Descent, Pre-Chorus Lift, Strip-Back Break, Pedal Riser, Gospel Turnaround, Half-Time Breath and Solo Melodic Fill. Arrangement comes first in the menu when the keys are the same or relative, Modulation otherwise. Picking a route puts its chords and its parts back to the route’s own.",
        "BARS sets the bridge to 1, 2, 4, 8 or 16 bars. One- and two-bar bridges play the route’s short turn; from four bars up it is drawn out into a longer progression. Breath cuts the bass and chords for the bridge’s last beat (its last six sixteenths when it is two bars or longer), so the next section lands harder. New chords writes the bridge’s chords again, and Reset puts its chords and its parts back to the route’s.",
        "The grid shows each part in each quarter of the bridge under its chords, tinted from the old key to the new. Click a cell to step it through Play, Build, Fill and Drop: Play as written, Build louder and opening upward, Fill a run into what comes next (for bass, melody and arp), Drop silent. The right column names the route, the two keys and why the route works.",
      ],
    },
    {
      title: "Harmony",
      body: [
        "The rings in the middle hold every chord that could take the selected one’s place: the key’s own nearest, borrowed and secondary chords next, outside moves on the rim. Click one and it takes over, and sounds.",
        "On the left, VOICING spreads the chord as Close, Drop 2, Spread, Shell, Quartal or Open, and COLOUR sets it as a triad, 7, 9 or 11+. On the right, the keyboard shows the chord as the chords part plays it, with the chord before as dots, what the two share, and the chord’s job. Inversion turns it up or down by two. Keep holds the chord when the harmony is written again, New chord replaces it, and Played puts in the chord you last held on your keyboard. Lead the voices is voice leading for the whole song.",
      ],
      sections: ["Harmony"],
    },
    {
      title: "Chords, Bass, Melody and Arp",
      body: [
        "Each part has its own page. On the left are its STYLE, REGISTER and RATE; RATE dims for a style that does not use it. The middle shows the part’s notes as they are sent, with each note’s velocity as a stem under it. Velocity and length are handles on the part’s first note: drag its stem’s dot for Velocity and its end for Length. On the right are Velocity, Length, Octave and Density, with Strum on the Chords page.",
        "Mute and Solo silence the part or play it alone. Keep leaves the part as it is when every part gets a new idea, and new parts are written round it. Ch sets the part’s MIDI channel, from its default (chords 1, bass 2, melody 3, arp 4) to any of the 16. New take writes the part again: Nudge changes its notes and keeps its rhythm, Twist changes its rhythm, Rewrite changes both, each trying six and keeping the one that fits best. The four tiles under it are other takes, the same style with another rhythm and line; click one to use it.",
        "Each part has a trick of its own. On the Arp page, Hocket makes the arp give way while the melody plays and fill its rests. On the Melody page, Contrary leans the melody against the bass’s moves, and Draw lets you draw the melody’s shape across its lane on the stage.",
      ],
      sections: ["Chords", "Bass", "Melody", "Arp"],
    },
    {
      title: "Groove",
      body: [
        "The grid has a cell for every sixteenth of the section or bridge in focus. Click a cell to step it through Accent, Rest, Fill and Roll 1/32, back to none, or right-click it to pick one, Roll 1/64 included. Accent plays the notes that start there louder, Rest silences what plays there, Fill adds a pickup into the next note for the bass, melody and arp, and a roll repeats the chords, melody and arp there at 1/32 or 1/64. ACTS ON sets which parts the cells change. PATTERNS fills the grid with Pocket, Breaks, Drop or Fill, and Clear empties it.",
        "KICK moves the bass round the song’s kick pattern in sections: Duck pushes a bass note that lands on a kick one or two sixteenths later, and Lock replaces the bass with the chord’s root on every kick. Ticks under each row show where Swing puts each sixteenth. Swing and Humanize are on the right.",
      ],
    },
    {
      title: "Motion and the matrix",
      body: [
        "Motion 1 and Motion 2 are shapes that move over bars, each with its own page, curve editor and shape strip. CLOCK is Sync, which follows the song’s position (the host’s, or the preview’s), or Retrig, which starts the shape at the first beat of each pass of the playing section or bridge.",
        "The matrix holds sixteen routes. Its sources are the eight macros, Motion 1 and 2, Phrase (0 at the start of each pass of what plays, rising to 1 at its end), Bridge (the same, but only while a bridge plays, for builds between sections) and Random (drawn from each note’s place, pitch and part, so the same note always draws the same). Its destinations are each part’s velocity, length and octave, Strum, Swing, and the Motion modulators’ speed, phase, swing and depth. A full-depth route moves a velocity or a length by 100 points, an octave by two octaves, Strum by 150 ms and Swing by 25 points. Routes are read at the note: each note takes its values when it starts.",
      ],
      sections: ["Motion 1", "Motion 2"],
    },
    {
      title: "Playing from a keyboard",
      body: [
        "MIDI notes C-1 to B-1 perform. C-1 to D#-1 launch sections A to D, through their bridges, on the Land grid. E-1 to G-1 tap bridges 1 to 4, and G#-1 to B-1 hold them until you let go. Bridge 1 runs from A to B, bridge 2 from B to C, and the last back to A.",
        "With One-key chords on, the white keys from C4 to B5 (MIDI 60 to 83) play the seven chords of the key now playing (in a bridge, the key it lands in): C plays the first degree, D the second, up to B the seventh. Each key sends the chord on the chords part and its root on the bass part, at the key’s velocity; from C5 up, the chord sounds an octave higher. The black keys in that range do nothing.",
        "Hold three or more notes anywhere else and Ligature names the chord; Played on the Harmony page puts it in the selected chord’s place. Only a Lead instance launches, fires or plays one-key chords: a follower takes those from its leader.",
      ],
    },
    {
      title: "Followers and Ligature Link",
      body: [
        "A Lead instance sends all four parts, each on its own channel. To give each part a track of its own, as in Ableton Live where a track cannot take one channel of another track’s MIDI, add a follower on each instrument’s track. A follower plays the Lead’s song and sends one part on channel 1. Leaders and followers pair up within a Link Group, A to D.",
        "Ligature can follow: set INSTANCE to Follow chords, bass, melody or arp. Ligature Link, installed with Ligature, is a smaller follower made for this. It takes the next free part by itself, and its window holds the group (A to D), its MIDI channel, Keys to hear it, the part, its style and register, New take, Keep, Mute, Solo and a MIDI drag. Its edits go to the Lead.",
      ],
      sections: ["Perform"],
    },
  ],
  parameters: {
    "macro{n}":
      "A macro: moves whatever the matrix routes it to. The first eight host parameters, so a controller’s first bank holds them.",
    land: "Where a launched section lands. Next bar: its bridge starts on the next bar and plays in full. 2 bars and Phrase (4 bars): it lands on the next 2- or 4-bar line of the playing section, its bridge timed backwards from there and shortened if there is no room.",
    scene:
      "Automate it to A, B, C or D to launch that section, through its bridge, on the Land grid, while the host or the preview plays. Host-only: it has no control in the window.",
    audition:
      "Ligature’s built-in sound, labelled Built-in sound on the Perform page. Turn it off when your own instruments play the MIDI; the MIDI is sent either way.",
    level:
      "The built-in sound’s level. Host-only: it has no control in the window.",
    beat: "A click on every beat, stronger on each bar’s first, through the built-in sound: it sounds only while Sound is on, and is not sent as MIDI.",
    keyChords:
      "White keys C4 to B5 play the seven chords of the key now playing: the chord on the chords part, its root on the bass part.",
    voices:
      "What the built-in sound plays through. Studio: Torus Glide for chords and melody, Lineage for bass, Strike Body for the arp, and a Datum kick in the click. Keys: a simpler built-in synth.",
    role: "Lead writes the song and sends all four parts. Follow chords, bass, melody or arp plays the Lead’s song in the same Link Group and sends only that part, on channel 1. Not automatable.",
    linkGroup:
      "The group, A to D, in which this instance leads or follows. Set it from your host: Ligature’s window has no control for it. Ligature Link has its own, the A to D buttons in its window. Not automatable.",
    chordsVelocity:
      "Scales the chords’ written velocities, up to twice (never past 127). At 0% the chords send nothing.",
    bassVelocity:
      "Scales the bass’s written velocities, up to twice (never past 127). At 0% the bass sends nothing.",
    melodyVelocity:
      "Scales the melody’s written velocities, up to twice (never past 127). At 0% the melody sends nothing.",
    arpVelocity:
      "Scales the arp’s written velocities, up to twice (never past 127). At 0% the arp sends nothing.",
    chordsLength:
      "How long the chords’ notes play against how they are written: 100% as written.",
    bassLength:
      "How long the bass’s notes play against how they are written: 100% as written. A bass note never rings past the next one.",
    melodyLength:
      "How long the melody’s notes play against how they are written: 100% as written. A melody note never rings past the next one.",
    arpLength:
      "How long the arp’s notes play against how they are written: 100% as written.",
    chordsOctave:
      "Moves the chords by whole octaves, shown in oct; a value between octaves plays at the nearest whole one.",
    bassOctave:
      "Moves the bass by whole octaves, shown in oct; a value between octaves plays at the nearest whole one.",
    melodyOctave:
      "Moves the melody by whole octaves, shown in oct; a value between octaves plays at the nearest whole one.",
    arpOctave:
      "Moves the arp by whole octaves, shown in oct; a value between octaves plays at the nearest whole one.",
    strum:
      "Spreads each chord of the chords part from its lowest note to its highest over this time.",
    swing:
      "Delays every second sixteenth of every part, as it plays: 50% is straight, 75% the most. The written notes stay where they are.",
    "motion{n}Speed":
      "Reads the modulator’s cycle faster or slower, in musical steps from ÷4 to ×4.",
    "motion{n}Phase": "Where the modulator’s cycle starts.",
    "motion{n}Swing":
      "Delays every second sixteenth of the modulator’s cycle: 50% is straight, 75% the most.",
    "motion{n}Depth":
      "How far the modulator moves what it is routed to. At 0 it sends nothing.",
    "motion{n}Shape":
      "The modulator’s wave. Custom plays the drawn curve, Drift is a smooth random walk, and ADSR a rise, fall, plateau and release drawn as one cycle.",
    "motion{n}Mode":
      "Sync follows the song’s position (the host’s, or the preview’s); Retrig starts the cycle at the first beat of each pass of the playing section or bridge.",
    "motion{n}Length": "The modulator’s cycle, from 32 bars to 1/32.",
    "motion{n}Feel":
      "Plays the length straight, dotted (×1.5) or as a triplet (×2/3).",
    chordsStyle:
      "The rhythm the chords are written in: held (Hold, Push, Swell), groove (Stabs, 2-Step, Pulse, House, Neo-Soul, Funk) or moving (Broken, Strum, Arp Comp).",
    bassStyle:
      "The bass’s pattern: foundation (Anchor, Sub Pulse, Halftime, Pedal), groove (Garage, Offbeat, Rolling, Octave, Funk, Acid) or melodic (Walking, Bounce).",
    melodyStyle:
      "The melody’s kind: a lead line (Motif, Hook, Answer, Lyrical, Top-Line), a riff (Pentatonic, Syncopated, Ostinato) or a texture (Cascade, Echo). Pentatonic keeps its own scale whatever Mood says. Off writes no melody.",
    arpStyle:
      "The arp’s pattern: classic (Up 16ths, Pluck 8ths, Pendulum, Cascade), rhythmic (Euclidean, Poly 3:4, Gate) or harmonic (Counter, Alberti, Harp). Off writes no arp.",
    chordsDensity:
      "How busy the chords are written. Energy adds to it or takes from it.",
    bassDensity:
      "How busy the bass is written. Energy adds to it or takes from it.",
    melodyDensity:
      "How busy the melody is written. Energy adds to it or takes from it.",
    arpDensity:
      "How busy the arp is written. Energy adds to it or takes from it.",
    chordsRegister:
      "Writes the chords an octave lower (Low) or higher (High) than Mid.",
    bassRegister:
      "Writes the bass an octave lower (Low) or higher (High) than Mid.",
    melodyRegister:
      "Writes the melody an octave lower (Low) or higher (High) than Mid.",
    arpRegister:
      "Writes the arp an octave lower (Low) or higher (High) than Mid.",
    chordsRate:
      "Writes the chords’ rhythm at half, normal or double speed. Hold, Push and Swell don’t use it.",
    bassRate:
      "Writes the bass’s rhythm at half, normal or double speed. Anchor and Halftime don’t use it.",
    melodyRate:
      "How long each phrase of the melody lasts: a bar at Normal, half a bar at Double, two bars at Half. A melody written with Tune from A keeps section A’s rhythm.",
    arpRate:
      "Writes the arp’s rhythm at half, normal or double speed. Counter doesn’t use it.",
    humanize:
      "Moves each written note’s timing and velocity a little, the same way every time it plays, so a loop stays a loop. A note on the very first step keeps its timing.",
    energy:
      "How busy and how open. Above the middle (55%) every part is written busier and a little louder, below it sparser and softer. Crossing 28%, 48% or 74% voices every section chord you haven’t kept as Shell, Close, Drop 2 or Open.",
    mood: "The mode the melody is written in: darker to the left (down to Phrygian in a minor key, Dorian in a major one), brighter to the right (up to Mixolydian in a minor key, Lydian in a major one), and the key’s own scale in the middle.",
    tempo:
      "The preview’s tempo, saved with the song and shown in BPM. While the host plays, its tempo wins.",
    voiceLead:
      "Lead the voices, on the Harmony page. On, each chord is voiced nearest the one before, so the voices move as little as they can; off, each chord is stacked from its root.",
  },
};

export default manual;
