import type { ProductManual } from "../manuals.ts";

const afterbar: ProductManual = {
  intro: [
    "Afterbar turns short recordings into editable MIDI and writes parts from a musical example and a brief. You can audition, edit, arpeggiate, save and export offline.",
    "Experimental. Features and saved projects may change at any time. There is no guarantee that a request will work or that a transcription will be accurate. Keep your recordings and export the notes you want to keep.",
  ],
  quickStart: [
    "In Ableton Live, put the VST3 after an instrument or on an audio track. In the standalone app, choose your audio device. Start with Try example to explore the four parts without an API key.",
    "Select a coloured cell and press Play. Choose Clip to hear it alone or Mix to add the other checked cells. Turn on Loop and compare takes with [ and ].",
    "Pull Drag MIDI, above the piano roll, onto an instrument track. Save a separate .afterbar project to keep the arrangement, choices and any source recordings.",
    "To work from your own audio, choose New and Record audio. Check the meters, set the bar count, arm and start the host transport. Amber waits for the downbeat. Coral REC and a growing waveform confirm capture.",
  ],
  examples: [
    {
      title: "A different rhythm above the same chords",
      start: "Try example",
      setup:
        "Open the example, choose Mix, turn on Loop and press Play. Find Chords and select one of its takes. Lower Audition level in your host if the preview covers your track.",
      steps: [
        "Click + Part and name it Arp. Below the name, change No arpeggio to Follow Chords.",
        "Pick a rate and click Up. Then try Bounce. These local takes work offline.",
        "Switch takes as the loop runs. Drag your favourite to a short plucked sound in your DAW.",
      ],
      listen:
        "Follow the top of each chord. Up returns to the bottom of the chord. Bounce comes back down through the notes. Check that the rests still let the bass through.",
      controls: ["audition"],
    },
    {
      title: "Two endings for the same loop",
      start: "Try example",
      setup:
        "Select A on Bass and choose Continue. The request should name Bass. If it says all parts, click that and choose Bass. Turn down Audition level if needed. Each generation here uses a separate paid OpenAI request.",
      steps: [
        "Ask for two bars. Try “Leave beat one empty, answer the kick with five short notes and stop before the downbeat.” Check the price on Continue from A, then click it.",
        "Change the brief to “Keep the opening pitch. Answer in triplets, then leave the last beat silent.” Click Another after A.",
        "Choose Chain, press Play and switch endings with [ and ]. Chain plays the loop, then the ending. To write what follows the second ending, select it. The button now reads Continue from and that take’s number. Another after A still starts from the first loop.",
      ],
      listen:
        "Check where your foot expects the loop to come back. If the answer runs over that point, shorten the last note in the roll. Compare the join again.",
      controls: ["audition"],
    },
  ],
  layout: [
    "Each row is a part. A holds a source, B holds a landing for a bridge, and the other cells hold takes. The solid cell is in focus. Check marks show the other selections. Look for a white outline and a moving line on playing clips.",
    "Below the piano roll, choose a mode. The line under the modes says what you are asking for. Click the coloured words in it to choose one part or all parts and the clip to start from, and type the number of bars. With all parts, the request works across pages and writes the parts whose chips are on under it. Mute and solo only change what you hear.",
  ],
  pages: [
    {
      title: "Connect and review a request",
      body: [
        "Connect accepts your own OpenAI API key. An API account with billing is required for analysis and generation. Check the price on the button before sending. Changing a prompt and asking again incurs another charge. Cancel may arrive after processing starts.",
        "Only use music you have permission to send. Open What the model gets beside the request to check every clip and recording for each action. Requests can include selected audio, MIDI, local measurements, part descriptions and your brief. Recording and auditioning alone send nothing.",
        "Keep the device loaded while it works. Save after the take arrives. Beside its suggested next move, Key names the key or mode the model heard, such as F# minor, so you can write your own parts to it. If a host recall changes the project during a request, Recover take opens the result in its original arrangement.",
      ],
    },
    {
      title: "Transcribe audio or split a band",
      body: [
        "Drop an aligned WAV and set its tempo and meter, or capture in time with the host. Use Play phrase to check the downbeat. For a solo instrument, choose Set up transcription, check the voicing and choose Transcribe.",
        "For a stereo band choose Identify parts and Analyse audio. Use this part prepares a single instrument. Use layout keeps a muted copy of the mix and creates the proposed rows. Check their names, voicings and timbres. Before requesting Split mix, click the chip of any part you don’t need under the request to leave it out. This second request writes MIDI for each part. It does not extract audio stems.",
        "The model receives the recording alongside local clues about pitch and timing. It can suggest notes outside those clues. Check octave jumps, fast attacks, inner chord voices and slides by ear. Choose Polyphonic if several pitches sound together. Mono is for one note at a time.",
      ],
    },
    {
      title: "Keep the groove and change the notes",
      body: [
        "In Live, route MIDI To the track containing Afterbar, then choose Afterbar in the lower menu. Choose Record MIDI, check the incoming velocity and set Bend to match the source before capture. You can also import MIDI.",
        "Play a bass rhythm on one key under a chord recording. Choose Vary and ask for “Deep roots on downbeats, climb into chord tones on short notes.” Write 3 takes requests pitches. Afterbar keeps the original starts, lengths, velocities and pitch wheel locally at 960 ticks per quarter note.",
        "On a matching phrase of two or more bars, open Pick bars and Play loop. Try Close for the first two bars, Lift for the third and Twist for the last. Save take keeps the cut. A note crossing a bar line belongs to its starting bar.",
      ],
    },
    {
      title: "Give MIDI a sound",
      body: [
        "MIDI leaves out the instrument’s attack, decay and effects. Select the MIDI cell and choose Print sound. Play its MIDI through your instrument with Afterbar after the effects. Arm audio print and start at the downbeat, or drop a bounced WAV of the clip or one bar on the cell.",
        "Hear print checks the sound. New prints start on Local only. Choose Last bar or Full print to include the sound in a request. When the request includes a recording lined up with its MIDI, What the model gets has a Sound map of where it still rings after the notes end. With Chain, Mix or Song chosen, a switch at the right below the roll counts the prints you hear, such as 1 print on. Click it to compare the guide sounds.",
      ],
    },
    {
      title: "Write the missing bars",
      body: [
        "Bridge writes the gap between A and B. Choose Chain to hear both joins. When Continue writes one part, the main button writes after the clip it names. Another after writes the selected take’s step again. With all parts, Continue writes what comes after each part’s selected clip.",
        "New part can fill an empty row using the other parts in the request. Replace asks for a different performance of an existing part. Add up to sixteen parts. Check how many parts the button names. Choose Song and press Play to hear the whole arrangement. Undo and Redo keep up to 32 edits while the device is loaded.",
      ],
    },
    {
      title: "Listen and route the result",
      sections: ["Playback"],
      body: [
        "In Live, drag individual clips to separate instrument tracks or drag the arrangement as multitrack MIDI. To play a part live, choose MIDI out and Focus. On a second instrument track, set MIDI From to the Afterbar track and then the plug-in. Set Monitor to In and start Live. MIDI out starts off. Avoid sending the result back into Afterbar.",
        "For drums, click the part’s name and choose your kit in the menu below it, such as Addictive Drums 2. The kit sets the keys that MIDI out and exports send. Check them against your drum preset. Custom keys, in the same menu, changes them one by one.",
        "Match the receiving instrument’s pitch wheel range to Bend in semitones. For an octave either way choose ±12 on both. Afterbar cannot set the synth’s range. Pitch bends use the channel wheel, so they affect all notes on that channel.",
      ],
    },
  ],
  parameters: {
    audition:
      "At zero the guide is silent. Use this when listening to a separate instrument driven by MIDI out.",
  },
};
export default afterbar;
