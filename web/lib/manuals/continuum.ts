// Resolvent's manual: its pages and every parameter, as products/continuum's code makes them
// (core/include/cn, engine/src/engine.cpp and mover.h, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";

const manual: ProductManual = {
  intro: [
    "Resolvent moves the pitches inside a sound without smearing it. It finds every partial in what comes in, the peaks that make a note, a chord or a voice, and glides each one, as a single piece with its own phase, to the nearest tone of a target: a chord or scale you choose or play, the harmonic series of one note, or the partials of another track through the sidechain. What is not a partial, breath, noise and the hits of drums, stays where it was, so a mix keeps its air and its punch while its harmony changes.",
    "Stack sings each partial again at the chord's other tones, so one line becomes a voiced chord that blooms, strums and drifts. An echo goes round the same mover, so each repeat moves further into the harmony, climbs by an interval, or darkens as it fades. Below the Low Guard nothing moves at all, so a kick and a bassline keep their weight, and the result finishes through a tilt, width, mix and a true-peak limiter.",
  ],
  quickStart: [
    "Insert Resolvent on an audio track, a bus or a full mix and play audio through it. No audio to hand? Pick a loop in AUDITION on the Output page (Bass, Break, Pad or Arp): it plays in place of the input at the host's tempo.",
    "Click the Target station and choose the NOTES and ROOT the sound should move toward, or play a chord into Resolvent from a MIDI track: with MIDI notes set the target on, the chord you hold becomes the target.",
    "Open the Glide station and raise Morph: at 0 nothing moves, at 100% every partial lands on a tone. Glide sets how quickly they slide there.",
    "Open the Stack station and drag the Stack rail up to hear each partial sung as a chord; VOICING picks which chord.",
    "Open the Echo station and drag the echo handle up to send the moved sound into the echo; Resolve and Climb make each repeat move further or climb.",
    "Open the library from the preset name and move the eight macros along the bottom to hear each preset's main moves.",
  ],
  examples: [
    {
      title: "Turn minor into major with one finger",
      preset: "MPE Glass Keys",
      setup:
        "Put Resolvent on a sustained pad or select Pad under Audition. Route a lower-zone MPE controller to the effect, keeping the channels separate. On Target choose Notes, leave MIDI notes set the target on and switch MPE In on.",
      steps: [
        "Hold F, A♭ and C for two bars. In the first bar, press into A♭. Watch the lanes for that note brighten in several octaves.",
        "In the second bar bend A♭ up one semitone to A. Keep the other two fingers still. A little movement goes a long way at the default ±48 semitone bend range.",
        "Slide up on the A to bring out its upper partials, then down to soften them. Let go quickly to drop that lane while F and C ring on.",
        "Repeat on a bass stem with MPE Reese Choir. Its 132 Hz Low Guard keeps the sub steady. If it feels too separate from the upper notes, lower the guard a little.",
      ],
      listen:
        "Listen for the third changing the mood while the fifth stays put. If the bend is hard to hear, raise Morph to 100% and widen Reach until the third catches more of the pad.",
      controls: ["target", "follow", "morph", "reach", "guardHz"],
    },
    {
      title: "Let an off-key stab resolve in the repeats",
      preset: "Resolving Dub",
      setup:
        "In a G minor breakdown, put Resolvent on a short horn stab on beat three. Pitch the sample 40 cents above D and leave the next bar empty on that track. The stab can keep its bite while the echoes settle into the backing.",
      steps: [
        "On Target, turn off MIDI notes set the target. Keep Root at G and Notes at Min7 so the repeats have G, B♭, D and F to aim for.",
        "Set Morph to 15% and Reach to 1.5 st. Start with Resolve at 0%. Play the stab against a held G minor seventh chord and listen for the tuning rubbing on each return.",
        "Leave Time at the dotted quarter and Feedback at 62%. Count the first two replies on the “and” of four and beat two of the next bar.",
        "Raise Resolve to 80%. Each pass moves the pitched part closer to the chord and sheds more of the breath behind the attack.",
      ],
      listen:
        "Solo the horn and compare the first repeat with the third. Bring the chords back. If the next change still carries the old harmony, cut Feedback to 38% and keep the first reply.",
      controls: ["morph", "reach", "resolve", "echoTime", "echoFeedback"],
    },
    {
      title: "Bend a held vowel through a chord change",
      preset: "Borrowed Chord",
      setup:
        "A sung “ah” lasts two bars, but the chords change halfway through. Insert Resolvent on the voice. On a separate track, play a plain organ sound holding A minor for a bar and F major for a bar.",
      steps: [
        "Feed the organ to the plug-in’s sidechain before its mixer fader. Pull that fader down so you hear the vocal alone. On Target, keep Sidechain selected and check that the lanes change at bar two.",
        "Use a close voicing above middle C. Keep C and A held across the change and move only E to F. The organ’s overtones also supply targets, so turn off its chorus and reverb.",
        "With Morph at 100%, compare Glide at 0 ms and 120 ms. Follow the bend across the bar line while the singer holds the same vowel.",
        "Raise Formant to 75% to keep the vowel recognisable. Leave Texture at 100% to keep the intake of breath.",
      ],
      listen:
        "Bring the organ back quietly. If the voice slides well past the chord change, shorten Glide to 45 ms. If the target display stays empty, check the sidechain feed with the organ fader down.",
      controls: ["target", "morph", "glide", "formant", "texture"],
    },
  ],
  layout: [
    "The window is the studio's: the top bar, the stage, the deck of pages and the macro bar. The stage's top line reads the target, the Morph and the echo's time, beside the source strip: Mod 1 to Mod 4, Env, Key, Bend, Wheel, Pressure and the matrix. Below it the Field is a loom on one frequency axis: the 48 loudest partials the engine moves are threads, drawn from now at the bottom up through the last three seconds, so a glide is a thread bending into a lane. The target's tones are its lanes, and the lanes glow as far as they reach and as hard as Morph pulls. The lanes are the target in your hand: drag one sideways and its note moves, in every octave, a semitone at a time (drag E down and C Major becomes C Minor); drag the root's lane and every note moves with it; on a Harmonics target any lane moves the whole series. A set of notes that is no named chord or scale becomes Custom, and the drag is one undo step. Its handles are the picture's own: ROOT on the root's lane (drag it along the octave), REACH beside it (drag to widen or narrow the pull), MORPH on the rail at the right (or drag up and down anywhere on the Field away from the lanes and the handles) and GUARD along the floor, under which nothing moves. Hovering reads the frequency, the note, what a drag there would move, how hard the target pulls and how long ago a thread played. Under the Field a keyboard on the same axis lights the target's notes and marks the ones MIDI holds; clicking a key puts its note in the target or takes it out (the root stays), and on a Harmonics target makes it the fundamental's note. While MIDI Notes holds a chord, setting the target by hand lets go of it.",
    "Along the bottom are the stations, Glide, Target, Stack, Echo and Output, each drawing its part of the sound small with a summary under it; click one to open its page in the deck. Resolvent opens at 1280 × 800, or smaller where the screen needs it (80% on a 1366 × 768 laptop); the size at the top bar's right end opens a menu from 70% to 200%, and the session keeps the size.",
    "Resolvent takes MIDI and a stereo sidechain as well as audio. Held notes set a Notes target when MIDI notes set the target is on (for Harmonics, the lowest sets the fundamental), restart the Retrig and Envelope modulators and feed the Key source; pitch bend, the mod wheel and aftertouch feed Bend, Wheel and Pressure. The sidechain is the Sidechain target. Its latency is one analysis window plus the limiter's look-ahead, about 87 ms at 48 kHz, which the host compensates.",
  ],
  pages: [
    {
      title: "Glide",
      body: [
        "Resolvent hears in windows of about 85 ms (4096 samples at 44.1 and 48 kHz, 8192 at 88.2 and 96 kHz), which tells two partials a semitone apart down to about 400 Hz. In each window it picks the peaks that stand above the spectrum around them by at least Focus's margin, and moves each one with the bins around it, so a partial keeps its shape, its level and its phase from one window to the next: a held note glides, it does not warble. Reach sets how far a tone pulls: a partial shares itself between the tones within its reach, the nearest most, and one with no tone within three and a half Reaches stays where it is.",
        "The picture draws where each pitch goes: the input's pitch along the bottom, the pitch it plays up the side, as a staircase at full Morph and a slope at none. Handles move Morph, Reach and Shift. Glide smooths each move, so a new chord is slid into rather than jumped to; Stretch spreads the partials away from the root or draws them toward it, Formant keeps the input's vowels in place as the pitches move, and Detune plays the moved partials sharp on the left and flat on the right. Hold the partials freezes them as they are, still moved by Morph and Shift, while the rest of the sound plays on.",
      ],
      sections: ["Glide"],
    },
    {
      title: "Target",
      body: [
        "TARGET picks what the partials move toward. Notes is a chord or scale (NOTES) on ROOT, in every octave, or Custom: the notes you put in with the keys or the Field's lanes, kept in CUSTOM NOTES as their intervals from the root (1 b3 5 is a minor triad). The keyboard draws the target with the input's spectrum under it, and clicking a key puts its note in or takes it out. Harmonics is the harmonic series of ROOT in OCTAVE, and Odd fades its even harmonics for a hollow, reedy colour. Sidechain takes its tones from the partials of the track sent to Resolvent's sidechain, so one sound moves into another's notes.",
        "MPE In stays with the session when you change presets. Channel 1 moves the whole chord with a default bend range of ±2 semitones. Channels 2–16 each carry one finger. In Notes, bend moves one family of lanes, pressure draws more sound into them and slide tilts them towards the highs or lows. In Harmonics the lowest finger controls the one series. Sidechain still follows the other track.",
        "The pedal holds each finger’s last bend and colour. A slow lift releases its pull over 380 ms, a fast one in as little as 95 ms. Once all the fingers lift, the target you set on the panel comes back. With MPE In off, the last chord stays until you replace it.",
        "Texture sets how much of what is not a partial is kept: at 100% the breath, the noise and the drums pass as they came, and lower leaves only the tuned part of the sound.",
      ],
      sections: ["Target"],
    },
    {
      title: "Stack",
      body: [
        "Stack sings each partial again at the target's tones that VOICING names: Triad a third and a fifth up, Open a fifth and an octave, Seventh a third, a fifth and a seventh, Octaves one down and one up, Sus a fourth and a fifth, Wide an octave down, a fifth up and a tenth. Each voice is the target tone nearest its interval from where the partial lands, so a voicing is always in key and in the target's own chord; REGISTER moves the voices an octave down or up. Stack sets how much of the partial is its voices: at 50% the partial and its voices sound together, at 100% only the voices. The partial and its voices share its energy, so the level stays where it was.",
        "Spread pans the voices apart, the first left, the second right and the third in the centre, at constant power. Bloom glides each voice up out of the partial's own pitch into its place, Strum brings each in that much after the one before, Drift lets each wander a few cents on its own slow cycle, left against right, and Shade tilts the voices by how far they are from the partial, in dB per octave: below 0 the upper voices are darker and a voice below the partial is stronger. The picture draws one partial on the root and its voices rising from it over time, each labelled with its note, its level and its side, with handles for Bloom on the first voice, Strum on the second and Stack on the rail.",
      ],
      sections: ["Stack"],
    },
    {
      title: "Echo",
      body: [
        "The echo takes the moved sound at Echo's send and repeats it at Time, in note values at the host's tempo. Every repeat goes back through the mover, so Resolve moves each one further toward the target and fades what is not a partial faster, Climb shifts each one by an interval, and Echo Tilt darkens or thins each pass without ever making one louder. Ping-Pong bounces the repeats between left and right, and Duck turns them down while the input plays so they fill the gaps.",
        "The picture draws the repeats as they will sound, each at its level and time, with a handle for Time and Echo sideways and up, and one for Feedback up and down. With Echo above 0, Resolvent tells the host how long its tail rings, down to 102 dB below the first repeat; with Hold on, or an audition loop playing, it tells the host the tail never ends.",
      ],
      sections: ["Echo"],
    },
    {
      title: "Output",
      body: [
        "Low Guard leaves the partials below Guard Below where they are and keeps them out of the echo, so the kick and the bass stay put and the repeats stay out of the low end. Tilt then tilts the moved sound around 1 kHz, Width narrows or widens it, and Mix blends it with the input, which is delayed to match, sample for sample. Output sets the level and the true-peak limiter holds it under Ceiling, between samples too.",
        "The picture draws what the chain does to the moved sound's tone: the guard's split, with a handle for Guard Below, and the tilt, with a handle for Tilt. AUDITION plays a built-in loop in place of the input, so a preset can be heard without a track.",
      ],
      sections: ["Output"],
    },
    {
      title: "Motion",
      body: [
        "Four modulators, Mod 1 to Mod 4, each with its own page. Each has a shape (Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom, Drift or ADSR), a mode (Sync, Retrig, Envelope, Free or Free R), a length or rate, Feel, Speed, Phase, Swing and Depth. Retrig, Envelope and Free R restart on a MIDI note sent to Resolvent. Follow makes a modulator play another's shape at a ratio. Mod 1 and Mod 2 are on in a new instance; Mod 3 and Mod 4 are off. Motion, on the matrix page, scales what every modulator sends.",
        "The matrix holds thirty-two routes. Its sources are the four modulators; Env, the input's level; Key, the last note held (0 at middle C, ±1 four octaves away); Bend; Wheel (CC1); Pressure (channel or poly aftertouch); and the eight macros. Each route can be scaled by a second source in its Via column. Its destinations are Resolvent's continuous values. In a new instance the macros are Loosen, Slide, Spread, Detune, Echo, Climb, Rise and Wide, the wheel loosens Morph and pressure widens Reach.",
      ],
      sections: ["Matrix", "Mod 1", "Mod 2", "Mod 3", "Mod 4"],
    },
  ],
  parameters: {
    "macro{n}":
      "The first eight host parameters, so a controller's first bank holds them.",
    morph:
      "Each partial moves that share of the way to its tone: at 50%, a partial a semitone off moves half a semitone.",
    focus: "Lower catches quieter partials; higher moves only the strongest.",
    follow: "Off, the target is the NOTES and ROOT you set.",
    hold: "While it is on, the host is told the tail never ends.",
    echo: "Above 0, the host is told how long the tail rings.",
    audition:
      "While a loop plays, the host is told the tail never ends. Loading a preset leaves it as it is.",
    "mod{n}Mode":
      "Sync follows the host's position; Retrig restarts on each MIDI note; Envelope plays once from the note; Free and Free R run in Hz, Free R restarting on each note.",
    "mod{n}Shape":
      "Steps plays eight random steps a cycle, Custom the drawn curve, Drift a smooth random walk, and ADSR a rise, fall, plateau and release.",
  },
};

export default manual;
