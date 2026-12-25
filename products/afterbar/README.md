# Afterbar

**[Download Afterbar free for macOS, Windows or Ubuntu](https://humanbeingaudio.com/plugins/afterbar#offer)** · [Manual](https://humanbeingaudio.com/plugins/afterbar/manual) · [Installers and checksums](https://github.com/human-being-audio/human-being-audio/releases?q=afterbar)

Experimental. Features and saved projects may change or stop working. Keep your originals and export the MIDI. Analysis and generation send your selected music and brief to OpenAI using your own API key and incur usage charges.

Afterbar is an experimental MIDI composer for macOS, Windows and Linux. Use the VST3 as an audio effect in Live or open the standalone app. Projects, editing, arpeggios, audition and MIDI export work offline.

Use **Audition level** in your host’s automation controls to balance Afterbar’s previews against the incoming track. The control leaves audio input and outgoing MIDI unchanged.

## When a take arrives

You can close the plug-in window while Afterbar works. Keep the device and the Live set loaded. Takes arrive on the processor, including while the editor is closed. Save the set after completion to include the music and latest receipt. If a host recall replaces the arrangement mid-request, **Recover take** opens the result in its original arrangement with MIDI out off. Undo returns to the recalled project. Recover the result before unloading the device. A pending request cannot survive removing the plug-in or quitting the host.

Afterbar sorts out-of-order notes, trims releases at the end or the next conflicting note, and omits out-of-range GM hits. It reports the changes. A simultaneous chord on a mono part is ambiguous. Check that part's voicing. If only some parts or variations work, Afterbar keeps them and names the skipped ones. Comparing takes with **[** and **]** preserves your edits and redo history.

## Play one key and build a bass line

1. Record or import a chord part on another part. An audio recording of a single instrument gives Afterbar timing and pitch clues. MIDI works too.
2. On Bass, play the rhythm on one key. Leave space, play accents and push or drag the beat. For a riff, play the actual notes. Select the MIDI clip and **Vary**. The phrase can span 1–8 bars with up to 256 notes. Leave three free take slots.
3. Check the price on **Write 3 takes** and press it. A single repeated key on a pitched part tells Afterbar to use the rhythm and look to the accompaniment for harmony. Close aims to keep the hook, Lift to climb, Twist to turn back toward the opening. For drums, listen for changes of kit piece around the main groove.
4. Choose **Mix**, turn on **Loop** and press **Play**. Use **[** and **]** to compare. **Pick bars** works on phrases of at least two bars with matching performances and different pitches. Select a whole take on the left or individual bars in the grid. **Solo** isolates your part. **Cancel** or Escape leaves your takes alone.

Afterbar keeps the timing, note lengths, velocities, rests and pitch wheel locally. Vary asks only for replacement pitches and one idea per take. A note that crosses a bar line belongs to its starting bar. If a new combination would overlap a note of the same pitch, change one of the neighbouring bars. The new notes use the guide sound. **Print sound** attaches the real instrument to your finished take.

## Start with a phrase

A new, empty session opens on the source chooser. You can record, import and listen before connecting an OpenAI account. **Open project**, **Try example** and **Skip to editor** take you straight to the arrangement. **New** returns to the chooser. Use **Undo** in the editor to recover the previous arrangement. In the editor, an empty project and **Help** offer **Try example** too.

- **Record audio** — Put Afterbar after the instrument or on a playing audio track. Check the left and right meters. A solo recording can carry timing, dynamics, pitch slides and intonation. A stereo mix can suggest several parts.
- **Record MIDI** — In Live, set the sending MIDI track’s [MIDI To](https://help.ableton.com/hc/en-us/articles/209070189-Accessing-the-MIDI-output-of-a-VST-plug-in) to the track containing Afterbar, then choose Afterbar in the lower menu. Check the note name and velocity. Set **Bend** to the original instrument’s pitch wheel range first.
- **Import file** — Drop an aligned WAV or MIDI file, or click **Choose file**. Set tempo and meter for WAV. Multitrack imports go straight to the editor. The standalone app starts on import.

Choose a bar count and click **Arm**. Amber pulses while waiting. In the [standalone app](#standalone), the count-in starts automatically. In the plug-in, start the DAW transport. If it is already running, the countdown shows the beats to the next downbeat. Coral **REC** means recording. Follow the waveform or the notes, bar, beat and time left. Check the routing if you see **No audio yet** or **No notes yet**. In the editor, click an empty A or B cell, **+ Source** or **+ Landing**, for the same three ways in. To record or import over a filled source or landing, right-click it and choose **Record or import over it…**. That cell then shows the recording. Click it or press Escape with the editor focused to cancel. The previous clip stays intact until a successful recording finishes.

**Play phrase** auditions the recording. **Start over** removes it. For MIDI, check pitch and velocity ranges, name the part and choose the voicing. Afterbar suggests Polyphonic for overlapping notes and, on channel 10, the drum kit you chose last. Correct the suggestion before **Continue in editor**.

For audio, **Set up transcription** prepares one part in A. For a band, **Identify parts → Analyse audio** sends the recording for a paid analysis. Inspect the proposed players and timbres. When analysis finds one instrument, **Use this part** puts the original recording in A and selects **Transcribe**. Review the name, character and voicing, then click **Transcribe** to create a MIDI take. For multiple instruments, **Use layout** sets up their parts and keeps the original mix muted. Applying a suggestion in an existing arrangement replaces the layout. Undo restores it. Edit or mute suggestions, then check the price on the button before starting the separate paid transcription.

## Give a MIDI clip its instrument sound

MIDI describes the hits. The same hits can come from a tight kit or a kit ringing out in a big room. A short recording gives the model evidence for choices like how much space to leave before the next snare. Afterbar calls that recording a **print**. Try it on the first MIDI phrase or on any generated take.

1. Select a MIDI cell. For Addictive Drums 2, choose **Addictive Drums 2** in the part's voice menu. The line above the roll then reads **plays Addictive Drums 2**. **Print sound** below the roll opens the routing guide. **Drag MIDI** sends that kit's keys.
2. In Live, put that MIDI on the instrument track. Place Afterbar after the instrument and any effects you want to capture. Alternatively, on a separate audio track use [Audio From, Post FX and Monitor In](https://www.ableton.com/en/live-manual/12/routing-and-i-o/) from the instrument track. Avoid monitoring the same return twice. Check the input level in the guide. Afterbar records what reaches its audio input, including other sounds on that path.
3. Stop the transport. Match tempo and meter, choose **Full clip** or **One bar of sound**, then click **Arm audio print** and play from the downbeat. Use **Escape** to cancel. In standalone, select the input device, turn MIDI out off and play the instrument into that input after the count-in. A bounced WAV is usually easier if the instrument is in a DAW.
4. Already bounced it? Drop one WAV on the MIDI cell or the sound strip, or choose **Load audio**. Include the exact clip length or one whole bar at the clip tempo. Trim any extra effect tail. A one-bar recording on a longer phrase is treated as an example of the sound, with its position unspecified.
5. Use **Hear print** to check the recording. **Play** on **Clip** still auditions the notes with the built-in preview. **Local only** is the default for every new or replacement print. **Last bar** sends only the end of a longer print, often enough for drum tone. **Full print** includes the whole recording, useful for phrasing across bars. The waveform highlights the chosen interval. A silent final bar cannot be selected.
6. Choose the next action. The line under the request lists everything that can go with it as chips: a check on a filled chip goes, a plus in a dashed chip stays behind, and one click moves it. A part's chip names the clips it sends, a print's chip sends its sound with its notes, and a recording's chip sends that A or B recording beside the notes, one at a time. **None** leaves a new part the brief alone and **All** puts every part back. Sent clips carry an arrow in the grid, and **Writes here** marks where the take will land. **What the model gets** shows each clip against the bars being written, what came before, what plays during and what they land on, with its instructions and the text the model reads. An asterisk there means the two generation buttons send different recordings. Mute and Solo change what you hear and never what is sent.

### See and hear the spaces

Open **What the model gets** beside the request. When an aligned recording is included, its **Sound map** is under the text the model reads. Choose a recording and step through the bars. White lines show the MIDI gates, coloured columns show sound after the instrument and effects, and mint marks quiet sixteenths. Compare a staccato chord with its delay still ringing. A MIDI rest can be full of sound.

Afterbar measures both channels locally and marks cells at least 18 dB below the loudest sixteenth of the shared excerpt. This is a relative energy threshold. Room noise, compression and overlapping instruments can hide gaps. A loud transient can make quieter playing look empty. Listen before deciding. The map leaves the notes at 960 ticks per quarter.

When composing with an aligned recording, the model receives the measured quiet intervals alongside the audio if any exist. Last bar measures only the requested bar and retains its original bar number. Local-only prints, unplaced one-bar examples, extra reference recordings and transcription requests get no map. Only accompaniment playing alongside your new music gets a suggestion to use the gaps. **Add to brief** names that part in an editable instruction. Undo removes the edit. Opening the map and adding a direction never send a request.

**Chain**, **Mix** and **Song** play full-length prints by default, including local recordings. The switch at the right of the sound strip shows how many prints are in that preview. Turn it off to hear MIDI guide sounds in place. One-bar examples of longer clips stay available through **Hear print**. **Clip** keeps the MIDI guide. The switch affects local listening only. MIDI out, files and the sharing choices below each clip stay unchanged.

A print follows its MIDI into Continue, Bridge, Replace and New part when the clip is used. Bridge uses A and B. Transcribe and Split mix use source audio directly and exclude attached prints. No recording is sent just by pressing Arm, playing it or saving. A saved session includes its local prints, so consider what you share. Saving a MIDI file includes only the performance. Editing notes detaches the old print. **Undo** restores the pair. Check the print again after changing instruments or drum mapping.

## Write a whole arrangement

1. Start from **Try example**, a recording, or a brief. **+ Part**, under the last part, adds a named instrument. Click a part's name to change its name, voicing, MIDI channel, bend range or arpeggio source, or to remove it. Start with drums, bass, chords and lead, then choose any combination of 1–16 parts. The arrows beside **PARTS** move through groups of five.
2. Choose **New part**, pick **all parts** from the request's part word, set a length and write a brief. Try “Four bars in D minor. Pizzicato bass on the offbeats, woodwinds answer the strings, leave beat four open.” Click a part's chip under the request to leave it out. All parts includes eligible rows on every page. Check the target count and the price on **Write … parts** before pressing it. One structured request covers the entire score. A long or dense arrangement may exceed the provider’s output limit. An incomplete score adds no takes.
3. **Play** plays what the scope beside it names, and **Loop** repeats it. **Mix** auditions every checked clip. **Clip** isolates the focus. **Chain** includes the line it continues and any bridge landing. **Song** does the same for all audible parts. Changing the scope while playing carries on from the same place. Press **Stop** to stop. The guide sounds are simple. Imported audio plays in its original form.
4. Compare with the take arrows or **[** and **]** while the editor has focus. Playback keeps its position. **Use idea** copies the suggested next move into the brief. Beside it, **Key** names the key or mode the model heard in the result with everything it was sent, such as F# minor or D Dorian, so you can write your own parts to it. It is also in the clip line above the roll and in the take's tooltip. A take has no key when none fits, as with drums alone or a chromatic passage, or when it was written before keys were returned. The keys of the takes in a request go back with it as a hint, so takes of one passage are not named in its relative key by turns; it is only a hint in the request's text, and your brief comes first: ask for another key or a chromatic passage and that is what is written. **What the model gets** shows the hint in the request's text.

### Try several endings for the same loop

1. Select A and **Continue**, with the part's own name as the request's part word. Press **Continue from A**. Play the **Chain** to hear the loop lead into Take 01.
2. Press **Another after A** for a second ending. Leave the brief alone for another interpretation, or change it and the bar count. Use **[** and **]** to compare takes.
3. For a longer phrase, select a favourite and press **Continue from Take 02**. **Another after Take 02** then tries that step again. Each generation is a separate paid request.

The big button always continues from the selected clip. The button below it writes another take of the step that made the selected take, from the clip it followed. It is absent when A, B, a bridge or a standalone take is selected. Each take's cell says where it came from: **after A**, **after 02** for the take it follows, or **to B** when it lands on B. A take that stands alone, such as an arpeggio, a join or an import, says nothing. Selecting a take lights the clips it follows in the part's colour, and the grid heading reads the line, such as **A › 01 › 05**. The request's clip word lists each clip with the same tag. The **Chain** plays the whole line from its first clip through the selected take and its landing. **Join** writes that line as one take.

A line can also start at B or a standalone take, including a transcription. Replacing A or B changes the music in that slot. Clearing a take starts its replies a line of their own. With **all parts** in the request, Continue advances the selected clips together and the request names each one. There and in other modes, **Regenerate** repeats the previous paid request with the same inputs and brief while that request is current in this editor.
5. Use **Save** to keep an independent `.afterbar` session. Open or drop it back on the editor. DAW state contains the same clips, source audio, choices, output channels, bend ranges, ideas, keys, brief and take costs. Long recordings can make projects large.

## Drum kit output

1. Click the part's name and choose the kit in its voice menu, or click the kit named in the line above the piano roll. The part becomes a drum part on that kit, as one undoable edit, for live MIDI output, clip drag, band export and full song export. **Live Rack / GM** passes pitches through unchanged. The ten layouts share Cutline’s pad assignments. Use them as starting points and check your instrument’s active key map. Some pads represent a different articulation, such as a rimshot for a clap. Select a hit in the roll to see the key it is sent on. The next drum part you make on this computer starts on the kit you chose last.
2. To change single keys, choose **Custom keys…** at the end of the same menu. Hits from A, B and all takes come first. Check the destination numbers against your kit. Type a MIDI key from 0 to 127 or use the minus and plus buttons. Custom keys stay in place when switching kits. **Reset** restores one key and **Reset all** clears every override for this part.
3. Choose **Apply keys** to save the mapping as one undoable edit. The part uses it for live MIDI output, clip drag, band export and full song export. The piano roll, local preview and material sent for generation keep the original notes. Every clip can be dragged out, saved and sent. A hit the kit has no key for takes the key of the nearest piece it has: a tambourine or shaker plays as the closed hat, a splash as the crash and a conga as a tom. Where two hits meet on one key, the louder one or the later one plays. **Check keys** appears beside the kit when a clip has such a hit, and its tooltip names it. Open it to choose another key.

Afterbar treats GM 37 as a side stick. Cutline’s third pad plays a ghost note. See the [BFD3 default map](https://internal.bfddrums.com/manuals/BFD30/bfd3_key_map_reference.htm) and [Addictive Drums 2 keymap](https://support.xlnaudio.com/hc/en-us/articles/16925247222045-Addictive-Drums-2-Keymap) for the corresponding articulations.

MIDI that enters a GM drums part through import, recording or the first screen is read through that part’s kit. Choose the kit before you import or record. The clip is stored on GM keys and plays back out on the keys it came in on, so an Addictive Drums 2 groove on an Addictive Drums 2 part shows and is sent for generation as kick, snare and closed hat. Addictive Drums 2 and BFD3 keys are read by the vendors’ maps: each stroke reads as the GM hit of its kit piece, open and closed hats and the ride’s bell apart. The other kits read their eight pads back, and your own assignments read back as the hits you assigned. The message says how the notes were read and names any key the kit’s map does not hold, such as a Flexi piece. Those notes read as the GM hits of their own numbers, so check them in the roll. A General MIDI file is read as GM without asking when it sends GM System On, or when every note is a GM drum and some note sits on a key the kit plays nothing on. Beside the message, **Read as GM instead** or **Read as *kit* instead** reads the same notes the other way as one undoable edit, until the project next changes. Live Rack / GM leaves notes unchanged. Changing a part’s kit later does not rewrite its clips.

## Routing help

Open **Routing** on the welcome screen or **Help** in the editor. Live 12 is the default guide. Afterbar selects REAPER or FL Studio when it recognizes the host. You can also choose **Other VST3 hosts**. Changing the guide updates the on-screen hints. Set up the actual routing in your DAW.

## Standalone

- Open **Audio/MIDI Settings** in the app. For audio, grant microphone permission, choose the device and clear **Mute audio input**. The recorded input stays out of the speaker mix. Use **Play phrase** to hear a recording. For MIDI, enable a controller or virtual port.
- Choose **Record audio** or **Record MIDI** and set a length, tempo and meter. The default is a silent one-bar count. Choose **Start now**, **Count 1 bar** or **Count 2 bars** before you arm. In the editor they sit with an empty A or B cell's ways in.
- For an audible cue, choose **Count only**. It falls silent as recording starts. Choose **Soft click** or **Click on** to hear the metronome throughout recording, preview and MIDI output. **Click off** keeps the visual count. You can change the sound while recording. The app remembers these choices separately from your saved music.
- Press **Arm**. Follow the amber beat markers and play as they turn into the coral recording display. Escape cancels. The higher click marks beat one. A 5/8 bar has five eighth-note clicks. If preview and MIDI output run together, the click follows preview.
- The click goes to your audio output only. Use headphones with a microphone to prevent acoustic bleed. In a DAW use its own metronome and transport.
- Select a MIDI output device in settings. **MIDI out → Focus** loops the current MIDI clip and **All** loops the audible MIDI parts. Choose **Off** to stop before recording. The standalone starts with MIDI out off when opening a saved project. Local preview works independently.

## Getting MIDI into Ableton Live 12

- **Drag all MIDI** onto empty space in Arrangement View. One [Type 1 MIDI file](https://help.ableton.com/hc/en-us/articles/209068169-Understanding-MIDI-files) carries the audible selections as separate named tracks. Give each part a different channel in its settings. Add your instruments in Live. With **Song** chosen beside **Play**, the button reads **Drag full song** and includes the sections in order. Choose **Mix** to return to the current selections. Transcribe or mute any audio included in the export first.
- Drag an individual MIDI cell or **Drag MIDI** on the clip's line onto a particular instrument track. Click **Drag MIDI** to save a file instead. Right-click a filled cell for the same commands as the clip's line, with **Save MIDI…** among them.
- For live playback, select **MIDI out → Focus** in the top bar. Create another MIDI track with an instrument. In its **MIDI From** choosers select the track containing Afterbar, then Afterbar itself. Set **Monitor** to **In** and start Live’s transport. **Focus** loops the selected MIDI clip, even on a muted row. **All** sends all audible MIDI selections. [Live merges internal channels](https://help.ableton.com/hc/en-us/articles/209070189-Accessing-the-MIDI-output-of-a-VST-plug-in), so use the file for separate voices, especially with pitch bends.
- The host play position and tempo drive MIDI out, anchored at PPQ zero. Shorter clips rest until the longest loops. A moving line under a cell marks outgoing MIDI. Local preview is independent. MIDI out starts off and does not echo input. Output releases held notes and stops with a warning if the event buffer would overflow.

## Pitch bends

**Bend ±2 st** in a part's settings, opened from its name, is that part’s instrument range in semitones. Choose the same range in the receiving synth and Afterbar, for example **±12 st** for an octave in either direction. The menu accepts 1–24, 36, 48 or 96. Afterbar cannot set a receiving instrument’s range. Changing the menu rescales wheel values for both drag and live output while keeping the original curve. If a bend is too wide, increase the range on both sides.

For MIDI import or capture, set the original range **before** loading the performance. Afterbar reads the 14-bit channel wheel. It does not interpret RPN range changes or MPE. A white line on a focused note traces pitch while the **Clip** plays. Bends stay at their clip positions when notes move.

For audio, choose **Mono → Transcribe** on a clean isolated melody. Afterbar combines the recording with local YIN pitch measurements, then maps sustained movements of at least 30 cents that fit within two semitones of a returned note. The output menu sets the destination scale independently. The detector avoids assigning individual bends inside polyphonic mixes. Check fast slides, vibrato and legato by ear.

## Connecting to OpenAI

**Connect** opens a masked key field with **Keep in Keychain** ticked. Connect saves the key in [macOS Keychain](https://developer.apple.com/documentation/security/ksecclassgenericpassword?language=objc), [Windows Credential Manager](https://learn.microsoft.com/en-us/windows/win32/api/wincred/nf-wincred-credwritew) or the [Linux keyring](https://gnome.pages.gitlab.gnome.org/libsecret/func.password_store_sync.html). Untick it to keep the key for this session only and leave any saved key untouched. Afterbar connects once per computer. A new instance, Live set or app finds a saved key by itself and the top bar reads **OpenAI**. It reads the key on the first Generate, Regenerate or Identify parts, so any system prompt follows your click, and keeps it while Afterbar is open. Every instance in a host shares the connection. **Replace key** swaps it and **Remove key** confirms, then deletes the saved key and disconnects every instance. Afterbar in another plug-in format in the same host finds the key gone at its next request. A key kept for this session only stays with the format it was typed into. If the saved key cannot be read, the sheet opens with the reason. Project and MIDI files never contain the key.

During a request, follow the activity strip for preparation, the OpenAI call, local checks and any optional second call. The clock shows elapsed time. You can audition the current phrase, clip or mix while waiting. **Escape** or **Cancel request** stops the request and keeps the score. A call already sent may still incur charges. Reopening the editor shows the same pending request. The provider streams the response. Afterbar checks the finished score before playing it.

The API bills separately from ChatGPT. **Analyse audio** and the generation buttons, including **Another** and **Regenerate**, send musical context to OpenAI. Only use recordings you can share. **Retry once if no take is usable** is off by default.

## Find your place

The solid cell is the clip you are editing. Check marks identify the choices in the other parts. The white outlines and moving cursors show what is playing. The preview clock reads bar, beat and tick within the beat. The vertical marker and shaded beat follow the rendered sound. The display follows Afterbar’s own audition. Seeking here leaves Live’s transport alone.

Click a bar ruler position to start there. **Rewind** plays from the beginning. **Loop** repeats the whole view. Click the lit Stop button. Space controls preview in standalone and stays with the DAW in the plug-in. The line above the piano roll identifies the editing target separately from the clips sounding now.

Click the **afterbar** wordmark at the top left, on the first screen or in the editor, for the About page every Human Being Audio plug-in shows: the version, the licence and links to what's new, the manual and the source code. Escape or the close button returns to where you were.

## From a recording to a bass part

1. Put an aligned recording on **Chords A**. Set the BPM and meter before dropping the recording. Choose **Transcribe** and read the request. Click **Transcribe Chords**. Audition the resulting MIDI against the original by selecting each cell and playing the clip.
2. Click **+ New take** on the empty Bass row. This chooses **New part**. Set the length and describe the bass. The dashed **Chords A audio** chip under the request sends the original A/B recording alongside the selected MIDI. Leave it dashed to use the selected clips and their enabled prints. Check the chips for each request.
3. Click **Write Bass**. The first part also fills an empty A. Choose **Continue** and press **Continue from Take 01** to write the next phrase, or **Replace** to write a different take for that section. Transcribe needs audio. A generated bass already contains MIDI.
4. Play the **Chain** for the source and reply, or the **Mix** to hear all the checked clips together. Pick an earlier take to branch. **Join** saves the complete MIDI phrase as another take.

## Arpeggios

Use **+ Part** or click a part's name, name it, and set its arpeggio menu to **Follow** a pitched MIDI part. Select the source clip on that row and return to the new part. Set the rate and click **Up**, **Down** or **Bounce** for an immediate offline take. Local patterns follow the active notes, velocities and rests with a three-quarter gate limited by the source release. Changing the chord source later leaves those takes intact. **New part** with this row focused requests a model variation.

## One full mix or separate stems

Select a recording on A or B and choose **Split mix**. Click its parts word, then **Analyse audio**, to have the parts identified. The proposal uses the stereo WAV and measured spectral cues. **Use layout** starts a score with a muted Mix row and up to 15 suggested parts. **Undo** restores the previous layout. Hover over a name to inspect the timbre and playing style. Adjust the roles, and click a part's chip under the request to leave it out of the split. **Split mix** is a separate paid action that writes editable MIDI transcriptions. Use the original Mix recording as an optional audio reference when writing new material.

For a known lineup, select the recording on A or B, choose **Split mix** directly and check the recording the request names. For separate stems, load one per row, choose **Transcribe** with **all parts** in the request and use equal lengths. Only rows in the request with audio are transcribed. Choose the part's own name there for one stem. No audio stems are generated.

## Write and revise

Choose **Mono**, **Polyphonic** or a drum kit to guide voicing. Read the request and click the large action button, which carries its price. Vary requests three takes for the selected part. The other modes request one take per target.

| Mode | Context sent from the parts in the request | Result |
| --- | --- | --- |
| Continue | The selected clip and the other parts' accompaniment | What comes after the selected clip, or another take of its step |
| Bridge | A, B and other parts' selected accompaniment takes | Only the missing bars |
| New part | Selected clips or a brief alone | A complementary line or new section |
| Vary | The selected MIDI performance and the other parts' accompaniment | Three pitch choices per phrase, with timing locked |
| Replace | Selected clips, including the part being replaced | Alternatives for the requested parts |
| Transcribe | Selected recording, or the part’s recording in A or B | A transcription of the played notes at the recording’s length |
| Split mix | One recording, with spectral pitch, time and stereo position cues and the times of drum hits | Separate MIDI takes for the parts in the request |

With one part named in the request, **Continue from** writes after the clip it names and **Another after** writes the selected take's step again. Bridge uses A and B even when you are comparing older bridges. A group continuation skips empty parts. New part can fill blank parts. Check the named targets and the chips under the request before sending. A project saved before parts had chips sends the parts it played. Context includes part names and roles. Generation uses the clips' clock when present. The top bar's tempo and meter set the clock for WAV import, MIDI files without clock events and writing from scratch.

- **Edit** — Click a note in the active clip. Drag it or stretch its right edge. Left and Right shift by one tick, Up and Down by one semitone. Shift changes those steps to 60 ticks and one octave. Option with horizontal arrows changes length, with vertical arrows changes velocity. Editing A or B creates a take. Editing a take updates it in place. Same-pitch overlaps are blocked.
- **Develop** — Rename a take in the name field on the clip's line above the roll. Rename a part by clicking its name in the grid. **Use as A** replaces the part’s A with the selection. **Join** combines the whole line, from its first clip through the selected take, and any bridge landing. A continuation stores a reference to its immediate predecessor. Clearing that take detaches its replies. Editing its notes changes what you hear before the reply. Choose **Clip** and **Play** to hear the joined take on its own.
- **Recall** — Each part holds 32 takes. **Clear** removes the selected cell. **Undo** and **Redo** run on the processor, survive closing the editor and keep up to 32 steps. Opening a saved project restores its music and selections. Undo history is local to the running instance.
- **Timing** — Shorter parts stop at their own ends. In song playback, the selected takes start together, each part's line leading up to them. Each new section waits until the longest audible part in the previous section finishes. The song MIDI export uses the same boundaries. Give every audible part a different channel and use MIDI throughout for multitrack export. Audio inputs must first be transcribed or excluded from MIDI exports.

## Recording and import

**Audio capture in Live 12** — Insert Afterbar on the playing audio track or after the instrument that makes the sound. For external input, select an audio input device in Live's Audio settings, choose the incoming channel and use [Monitor In or Auto with the Live track armed](https://www.ableton.com/en/live-manual/12/routing-and-i-o/). Check the track meter. Afterbar records the audio entering the effect.

Click an empty A, choose Record audio, set the length to one bar and press Arm in Afterbar. Start Live playback and keep the transport running past the end of the bar. The percentage and waveform advance in A. The large display shows both channels and the peak level. Play the **Clip** to check it. To turn it into MIDI choose Transcribe and click the action button, or choose Continue to write what comes next.

Silence or missing MIDI keeps the previous clip in place. A stopped transport holds capture at the armed stage.

- **Audio** — Set tempo and meter first. Drop one aligned audio file on an empty A or B cell, or up to 16 stems together starting on the first part. An audio file dropped on MIDI attaches a print. To replace a filled A or B, right-click it, choose **Record or import over it…** and then **Import file**. The file reader takes the first two channels and treats non-finite samples as silence. For a batch, check file order against the part names. Files start on beat one and must contain whole bars within one sample, so an MP3 is refused: it starts after beat one and pads its end. Distinct stereo channels survive capture, import, project save, audition and WAV upload. Identical channels use mono storage.
- **MIDI** — Drop a single part on its destination. A multitrack or multichannel file fills parts from the top, one part per track/channel pair. Check the roles and channels after import. Files use 960 ticks per quarter, tempo, meter and explicit track ends. Individual exports use SMF type 0 and band exports use type 1. Audio passes through the effect. Channel 10 is interpreted as GM drums on import.
- **Host capture** — Click an empty A or B, choose Record MIDI or Record audio, enter 1–128 bars and click **Arm**. Start playback before the first notes. Recording starts on a downbeat and requires [host tempo, meter, PPQ and last bar start](https://docs.juce.com/master/classjuce_1_1AudioPlayHead_1_1PositionInfo.html). Stop, seek, loop jump or tempo change interrupts capture. Held notes end at the take boundary. Audio records one stem per pass. The standalone has no DAW transport.
- **Every part at once** — After **Record MIDI**, change **This part** beside the length to every part, such as **All 4 parts**. Incoming channel numbers must match the parts' distinct channels. Empty channels leave their parts unchanged. Host routing must preserve those channels. The channel test used a simulated host. Separate MIDI files work for hosts that merge channels.
- **Limits** — 16,384 notes per clip or capture, 128 input bars, 1–64 output bars, 32 simultaneous preview voices. Constant 20–400 BPM, 1–32 beats, denominator 2, 4, 8 or 16. WAV up to 150 seconds and 18 million frames per slot at 8–192 kHz. Combined requests allow up to 33.5 million samples across all channels. Session size is bounded at 640 MiB including space reserved for metadata. Each copy of a recording counts separately. Provider output limits may prevent a dense score from completing. Each clip supports up to 16,384 pitch wheel events. Other controllers, pedals and aftertouch are outside the note representation.

## Representation and cost

The timing scheme draws on [REMI's bar and position representation](https://arxiv.org/abs/2002.00212). Each bar is a flat array of integer groups. Each group gives the onset within that bar, MIDI pitch, duration in ticks and velocity. For example, `[[0,60,466,98,477,64,231,75],[],0]` plays two notes, rests a bar, then reuses bar zero. Only exact input repeats get references. Every output bar is explicit in these modes. Vary returns one MIDI key per original note in order, including repeated bars. Durations can cross bar lines. At 174 BPM one tick is about 0.36 ms.

[Structured Outputs](https://developers.openai.com/api/docs/guides/structured-outputs) constrains the response layout. Local checks enforce track order, bars, ranges, note counts, releases, chronology, monophony when requested and the GM percussion range. [Audio input](https://developers.openai.com/api/docs/guides/audio-understanding) uses mono or stereo 16-bit WAV. Isolated clips get measured attacks, YIN pitch clues or spectral peaks for polyphonic material. Split mix measures sustained spectral peaks in overlapping 125 ms windows at 25 ms intervals, including their left and right balance. Peaks can be overtones. It also lists each sharp rise above 4 kHz with its level, which is where hats, cymbals and snares show. A kick does not show there. Legato and quiet notes can escape detection.

**Retry once if no take is usable** permits one additional paid request if no part of the draft is usable. It sends the original context and draft again. Pitch differences are listening hints and never trigger a paid review alone. No automatic retries on HTTP errors, incomplete streams or refusals. Requests use [Responses streaming](https://developers.openai.com/api/docs/guides/streaming-responses/) over HTTPS with redirects refused and `store: false`. This setting does not guarantee zero provider retention.

The [audio upload](https://developers.openai.com/api/docs/guides/audio-understanding/) keeps both channels. Afterbar resamples rates above 48 kHz for upload, scales both channels together if a peak exceeds full scale and reports the reduction. Original recordings stay at their native level and rate. Check **What the model gets** before generating. Split mix can use a mix left out of the request as the transcription source. Selected recordings on the other parts in the request can be sent in full.

The price on each button uses expected note density, compressed input, audio length and cold-cache assumptions. With the retry ticked it includes the second call. Output tokens are capped per call based on parts, bars and density. Input charges are separate. It is a planning figure, not a spending limit. After a reply, In, Read, Write and Out show reported usage. An omitted cache write count is counted as zero. Missing or inconsistent totals show Price unknown and leave the music intact. Take cost is for the entire generation across all targets. Count it once. The [explicit cache breakpoint](https://developers.openai.com/api/docs/guides/prompt-caching) follows the musical context before the changing brief and targets. Short inputs or changing prefixes may receive no cache benefit.

[OpenAI Standard rates](https://developers.openai.com/api/docs/pricing) used on 12 December 2026, USD per million tokens for GPT-6.3 Astra. Subtract reads and writes from total input before pricing the remainder. The service invoice is authoritative.

| Input size | Ordinary input | Cached reads | 30-minute writes | Output |
| --- | ---: | ---: | ---: | ---: |
| Up to 272,000 tokens | $8 | $0.40 | $10 | $40 |
| Above 272,000 tokens | $16 | $0.80 | $20 | $60 |

## Measurements on 12 December 2026

The API trials used authored MIDI, synthetic stems and mixes rendered from them. The scores and times are individual observations. A structurally valid take can still sound wrong.

| Trial | Observed result |
| --- | --- |
| 128 notes in eight identical bars, OpenAI input token counter | Named objects 2,287 tokens. Flat 96 PPQ 1,031. Flat 960 PPQ 1,119. Deltas at 960 PPQ 1,031. Exact input references at 960 PPQ 160. The humanized variant with two repeated bars used 845. |
| Two minutes of repeated MIDI, 87 bars at 174 BPM | 543 input notes, 634 request tokens. Four bars returned with 44 notes and 438 output tokens in 6.55 s. |
| 7/8 riff at 181 BPM, transpose by two semitones | The model preserved all 56 onsets, lengths and velocities with the correct pitches. One run, $0.0281. |
| Two synthetic bars per stem at 120 BPM | Two runs for each of four requested replacements succeeded, with the other parts unchanged. Final run cost $0.0156–0.0223 per part. |
| Four-stem continuation | One request returned 29 drum hits, 14 bass notes, 22 chord notes and 18 lead notes, 17.75 s and $0.0451. |
| Editor bridge with selected backing takes | A two-bar source, four-bar bass bridge and one-bar landing. 26 generated notes in 5.55 s. Price shown $0.0427, reported usage valued at $0.0359. |
| Reusing eight bars across bass and lead requests | 1,026 cache tokens written, then 1,026 read. First request $0.0197, second $0.0100. The two output lengths differed slightly. |

### Split mix drums on 13 December 2026

Repeating the mix test under **Earlier workflow trials** showed that its drums were the unstable part. Twelve runs, four of each mix, matched all 38 pitched notes every time. The drums matched between 8 and 24 of 24, and five runs matched 15 or fewer. Those requests carried the spectral lines and no list of drum hits.

Split mix now also sends each sharp rise above 4 kHz with its level. Twelve more runs with that list matched 22 drum hits every time.

| Stereo quartet, four runs each | Matched of 248 | Matched drums of 96 | Runs with 15 or fewer drums |
| --- | ---: | ---: | ---: |
| Wide panning, before | 228 | 76 | 1 |
| Narrower panning, before | 208 | 56 | 3 |
| Changed panning and an echo, before | 232 | 80 | 1 |
| Wide panning, with drum hits | 240 | 88 | 0 |
| Narrower panning, with drum hits | 240 | 88 | 0 |
| Changed panning and an echo, with drum hits | 239 | 88 | 0 |

The two hits missed in every run with the list are the off-beat kicks, which the model placed on beat three. A kick has no rise above 4 kHz. On the echoed mix each of those four runs also returned a short extra chord of three or six notes. The twelve runs with the list cost $0.034 each on average.

### Arranger trials

| Trial | Observed result |
| --- | --- |
| Ten-part chamber score, four bars at 108 BPM | One request, 134 notes, 35.36 seconds, $0.06392. All ten names, channels and note lists matched on reimport. A separate VST3 host received 134 note-ons and 134 note-offs across ten channels. |
| Blind analysis and extraction of a two-bar synthetic stereo quartet | Identified kit, bass, chords and lead. 38/38 pitched notes and 18/24 drum hits matched within 50 ms. Six extra percussion events. Analysis $0.01823 and split $0.03146. |
| Stereo keys, new bass, continuation, regenerate | Four calls totalling $0.04977. The editor kept both 16-note continuations linked to the same 14-note bass phrase. |
| One 100-cent slide followed by a steady tone | Two notes and 28 wheel events, all on the first note. The VST3 host measured a peak of 101.00 cents at ±2 and 101.07 cents at ±12. Transcription cost $0.00705. |

### Earlier workflow trials

The editor test loaded stereo chord audio, transcribed 12 notes, wrote 14 bass notes with the original audio included as a reference and continued with 16 more. Undo, redo, preview, session recall and MIDI export were checked. The three generation costs totalled about $0.036. A separate 181 BPM 7/8 test returned 131 notes over three bars for four parts. The five-part example generated 46 arp notes. All 46 were chord tones at their onsets and none were in unison with the lead at those instants.

The mix test used the same two bars at 120 BPM throughout. A hit means one-to-one pitch and onset matching within 50 ms. The output count includes extra notes. These are individual trials. The model can vary even with the same input.

| Stereo quartet | Matched of 62 | Returned | Matched drums of 24 |
| --- | ---: | ---: | ---: |
| Recording alone | 35 | 121 | 20 |
| With measured partials | 60 | 62 | 22 |
| Same mix repeated | 60 | 68 | 22 |
| Narrower panning | 52 | 58 | 14 |
| Changed panning and an echo | 60 | 62 | 22 |

All four trials with spectral cues matched the 38 pitched notes. The synthetic sources have simple timbres. This is a proof of concept for finding parts by ear and editing them, with no established accuracy on mastered commercial recordings.

### Phrasing and one-key bass in 0.11.0

We completed 54 paid requests with synthetic inputs. Reported usage came to about $1.19 at the rates in this build. These are small controlled examples. The numbers measure timing and pitch, without a preference score.

- We tested funk bass, a bent lead in 7/8, two-step drums and electric piano twice each. Asking for every event and asking for pitches alone both preserved all 750 note positions, lengths and velocities across 24 takes each. Returning pitches alone cut output from 7,594 to 2,255 tokens. Median elapsed time fell from 12.44 to 5.95 seconds and the eight-request price fell from $0.370 to $0.154. A second run with revised instructions and mapped kits took a median 5.71 seconds and cost $0.126. It returned 23 distinct pitch sequences across 24 takes. A repeat request can revisit an earlier idea.
- We then tried one repeated bass key against six four-bar stereo piano phrases at 88, 102 and 151 BPM. Each chord was a clean root-position triad with the root doubled. Each request returned three lines, so 72 first notes represent 24 bars of context. We checked the pitch class of the first bass note in each bar against the known root.
- With an empty user brief, the audio and timing map without measured pitches scored **0/72**. Measured pitches with the timing map scored **72/72** with or without the recording. An earlier trial with a written brief and both inputs also scored 72/72. The built-in one-key instruction asks for roots. This test tells us to keep the pitch measurements. It cannot tell us how well a dense mix, an inversion, a different tempo or a real band will work. In the condition with no pitch measurements, 21 of those 72 notes were still chord tones.
- To test intentional inversions, we gave the same six recordings and measurements a different brief. Close was asked for roots, Lift for thirds and Twist for fifths on the first bass attack. Each hit its requested pitch class on 24 of 24 bars. These are controlled examples. Try picking from different rows by ear.

### Timing and listening in 0.10.0

We held two bars of chord MIDI constant, moved the delayed repeats to complementary offbeats, and requested bass at 97, 120 and 162 BPM. We used two briefs, one precise and one loose. One response per condition and backing gives a small exploratory sample. The MIDI-only response for each tempo and brief was replayed against both backings. The 24 opportunities per condition come from six two-bar comparisons, with four answers per comparison. They are not independent trials.

| Inputs | Precise answers on the quieter offbeat | Loose brief, bass attacks near an echo | Loose brief, notes touching any echo |
| --- | ---: | ---: | ---: |
| MIDI | 12/24 | 20/54 | 24/54 |
| MIDI and stereo recording | 16/24 | 23/54 | 24/54 |
| Recording and MIDI with written advice | 19/24 | 19/53 | 24/53 |
| Recording and MIDI with advice and measured times | 24/24 | 0/39 | 10/39 |

A precise hit requires one onset in that half-bar, within 60 ticks of the target. Near means within 120 ticks of an echo onset. Touching means the MIDI note overlaps any part of the 350-tick echo. Across the loose trials the four rows overlapped 6,417, 6,845, 5,939 and 1,002 ticks out of 8,400 echo ticks. These scores ignore pitch, decay level and preference. With timing information the model also played fewer notes. Compare the takes by ear.

In a separate 7/8 mallet test at 137.3 BPM, the MIDI-only sidestick part missed all four openings. Both audio conditions found eight out of eight across the two versions. The map added no hits here. All 47 requests used synthetic sources with review disabled and completed in one call each. The total from reported usage was $0.489776. The map and advice added 101–123 input tokens to the two-bar keyboard calls. A future run may differ.

### Instrument sound in 0.9.0

The same two bars of drum MIDI at 120 BPM drove three one-bar continuation requests. Two runs used the final two seconds of a synthetic kit, dry or with an added ringing tail. With MIDI alone the model called decay unknown. With audio alone as the added clue it described **both** kits as short. All three results had ten hat hits.

For aligned drum prints, Afterbar now measures whole-kit RMS 125–200 ms after an attack relative to its first 50 ms. It supplies the median in dB when at least three attacks in the chosen excerpt have 200 ms clear of another MIDI hit. Room sound, earlier hits and timing offsets can affect it. This measurement cannot identify the decay of an individual drum.

With this clue enabled, the second comparison returned nine hat hits with MIDI only, nine with the dry print and eight with the ringing print. It described the dry kit as short and the ringing one as sustained. One run per condition is no reliable measure of preference or accuracy. The six completed requests cost $0.066728 from returned usage.

The offline processor test also captured the first four bars of an Addictive Drums 2 render, 384,000 frames per channel at 48 kHz. Both channels matched sample for sample and the 52-hit MIDI export stayed byte-identical. Only synthetic audio was used in the model comparison.

### Standalone metronome in 0.8.0

- The 5/8 timing test at 137.3 BPM uses alternating 127- and 1,024-sample blocks. It verifies separate left and right inputs sample for sample through a two-bar count, a count-only pass and an immediate start.
- At 128 BPM the click and MIDI loop tests check 32 consecutive beats at 44.1, 48 and 96 kHz, including half-sample boundaries. These checks measure the audio callback. Physical devices can add latency.

### Recording and routing in 0.7.0

- A standalone processor with no DAW playhead counted in one bar of 3/4, then recorded 57,600 samples at 150 BPM and 48 kHz. Tests checked MIDI onsets, pitch reset on stop and tempo edits. The microphone input stayed out of the output.
- The installed Addictive Drums 2 VST3 produced audio on 11 mapped keys across five passes. A four-bar, 52-hit MIDI file rendered at 48 kHz. These are offline instrument checks.
- Offline editor tests held a request open, exercised audition, cancellation and an optional second call, and confirmed a single-instrument analysis without starting a second request.

### Drum outputs in 0.6.0

A macOS test host played the same four-bar, 52-hit phrase through the VST3 with Live Rack / GM, BFD3 and Addictive Drums 2 maps. All 312 note-on and note-off messages matched their exported MIDI files in sample time, key, channel and velocity. These checks cover MIDI delivery. The instruments’ sounds and physical routing in each DAW still need a listening test.

### First phrase in 0.5.0

The native editor recorded a two-bar stereo quartet at 120 BPM from a simulated host. The captured channels matched the source sample for sample. In one live API run, Identify parts proposed Bass, Kit, Chords and Lead. Transcription produced a four-track MIDI file. Using the same one-to-one pitch match within 50 ms, bass matched 10 of 10, chords 12 of 12 and lead 16 of 16. The kit matched 18 of 24 with two extra hits. The two requests together cost about $0.0605 at the rates above.

### Earlier isolated-stem tests

For transcription, a match requires the correct MIDI pitch within 50 ms of an authored onset, one-to-one. Initially none of the 12 chord tones matched. Spectral pitch analysis recovered the pitches but a review pass split held chords into 96 notes. A longer energy comparison reduced false attacks from 32 to the four actual chords. Across four subsequent runs on the same two bars, all 152 pitched notes matched with no extras. Drums matched 88 of 96 hits with 14 extras. In the last run the mean absolute duration error was 78 ticks on bass, 108 on chords and 30 on lead. At 120 BPM these are about 41, 56 and 16 ms. Real instruments, bleed, effects and full mixes need separate evaluation.

Live 12.4.17 scanned and loaded the 0.2.0 VST3 on macOS. The editor harness exercised generation, file drops, state recall and MIDI round trips. Each release's packages for macOS, Windows and Ubuntu come from the studio's release workflow. It builds each platform, runs these tests, installs the package and validates the installed plug-in. On Windows it also opens the installed app and checks that the editor's controls are on screen. Physical drag from the floating editor into a Live slot and host channel routing remain unverified.

## Build and check on macOS

From `products/afterbar` with Xcode command-line tools, CMake 3.25+ and Ninja installed, run

```sh
cmake --preset release -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset release
ctest --preset release
open build/release/plugin/Afterbar_artefacts/Release/Standalone/Afterbar.app
```

Both the standalone and VST3 are local, ad hoc signed builds in `build/release/plugin/Afterbar_artefacts/Release`. To use the VST3 in a DAW, copy Afterbar.vst3 into your user VST3 folder and rescan. No catalog installation or release step runs.

## Build and check on Windows and Linux

Use the same Ninja configure, build and CTest commands from the product directory. On Linux install the JUCE build prerequisites plus libcurl development files (7.84 or later), pkg-config and libsecret-1-dev. Run GUI tests under a desktop or Xvfb. Saving requires a Secret Service provider in the desktop session.

On Windows use an x64 Visual Studio developer shell with clang-cl. Pass the vcpkg CMake toolchain and `-DVCPKG_TARGET_TRIPLET=x64-windows-static` at configure time. The manifest pins libcurl with Windows TLS support. Test key persistence in a signed-in Windows session. Network-only logons have no credential set.

## Optional online trials

The ordinary suite is offline. These optional Catch2 selections send requests to OpenAI and incur API charges. Each needs a valid API key in `OPENAI_API_KEY` and `AFTERBAR_PAID=1` in the test process environment, and is skipped without the second, so a name pattern never spends. Run in the build folder to keep the editor's example files there.

```sh
cd build/release/tests
export AFTERBAR_PAID=1
./afterbar-tests '[live]'
./afterbar-tests '[measure]'
./afterbar-tests '[band]'
./afterbar-tests '[riff]'
./afterbar-tests '[editor-live]'
./afterbar-tests '[studio-live]'
./afterbar-tests '[complex]'
./afterbar-tests '[arp-live]'
./afterbar-tests '[ten-live]'
./afterbar-tests '[discover-live]'
./afterbar-tests '[bend-live]'
./afterbar-tests '[welcome-live]'
./afterbar-tests '[print-live]'
```

To check real-time capture and preview on Ubuntu with Clang 22, run `cmake --workflow --preset rtsan` from the product directory.

The probe checks output notes and pitch wheel events, then exercises MIDI and audio at 44.1, 48 and 96 kHz in blocks of 32, 127, 256, 511 and 1024 samples. It checks completion and captured length. It does not instrument the DAW or network worker.

### Repeat the listening experiment

These tests make paid calls using OPENAI_API_KEY from the process environment, with `AFTERBAR_PAID=1`. From the Afterbar source folder, use a new empty output directory. Each condition refuses to overwrite previous results. The last command rescans saved JSON and is offline.

```sh
mkdir build/listening
cd build/listening
export AFTERBAR_PAID=1
for arm in midi print guidance measured; do
    AFTERBAR_STUDY="$arm" ../release/tests/afterbar-tests '[listening]' || break
done
../release/tests/afterbar-tests '[listening-odd]'
python3 ../../study.py
```

The keyboard conditions write JSON, MIDI and Afterbar projects. The odd-meter trial prints expected and actual events and saves its five projects. Use the same instrument for all takes when judging groove. Our approach pairs note measurements with blind listening, following the [OpenAI evaluation guide](https://developers.openai.com/api/docs/guides/evaluation-best-practices/).

### Repeat the phrasing experiment

The first two loops make paid calls using OPENAI_API_KEY, with `AFTERBAR_PAID=1`. Each arm writes to a new directory. The last three commands exercise the editor, assemble the two band projects and score saved files offline. Run from the products/afterbar folder. The archived pilot used earlier instructions. Reruns use the current prompt and results can vary.

```sh
mkdir build/release/tests/phrasing
cd build/release/tests/phrasing
export AFTERBAR_PAID=1
for arm in full vary final; do
    AFTERBAR_PHRASES="$arm" ../afterbar-tests '[phrases]' || break
done
for arm in tap wave hints tuned inversions; do
    AFTERBAR_TAP="$arm" ../afterbar-tests '[tap]' || break
done
../afterbar-tests '[phrase-examples]'
../afterbar-tests '[one-key-band]'
uv run --no-project --with cbor2 --with mido python ../../../../measure_phrases.py
```

The wave arm removes the pitch measurements from the request. The hints arm removes the waveform. Both keep the timing map. The saved projects retain the same original audio for audition in every condition.

### Offline selections that need files or a desktop

These hidden selections make no calls. The ordinary suite leaves them out because each needs something it does not have. Run them from `build/release/tests`.

```sh
AFTERBAR_EXAMPLES="/path/to/a folder of projects" ./afterbar-tests '[examples]'
./afterbar-tests '[kit-examples]'
./afterbar-tests '[arranger-examples]'
./afterbar-tests '[desktop-keyboard]'
```

- `[examples]` reopens every `.afterbar` project under the folder, checks that saving it again gives the same bytes and reads every MIDI file there.
- `[kit-examples]` writes one groove through the GM, BFD3 and Addictive Drums 2 layouts into a **Kit maps** folder.
- `[arranger-examples]` opens results saved by `[ten-live]`, `[discover-live]` and `[bend-live]` in the editor. Those trials write to `Chamber-<id>`, `Discovery-<id>` and `Slide-<id>` so a rerun never overwrites a result. Rename the run you want to check to `Chamber`, `Discovery` and `Slide` first.
- `[desktop-keyboard]` types into the editor, so it needs a desktop session with keyboard focus.
