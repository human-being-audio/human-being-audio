# State machines

What in this repository moves between states, what must always hold, and which bad states the code could reach. It covers the plug-ins, the shared modules, Stage, the website and the release tooling.

- **Basis.** Surveyed on 27 December 2026 at commit `c7ee4ea4a`. The tables describe the code with the fixes below in place. "Before" means that commit.
- **By run** means a test or a small program reached the bad state in the real code. **By reading** means the path is in the code and nobody has watched it happen.
- **Every fixed bug names its regression test.** Unless its entry says otherwise, that test failed on the code before the fix and passes after it.
- Tables name files and functions, not line numbers. An empty guard means none.

Contents: [issues, by impact](#issues-by-impact) · [the bugs](#the-bugs) · [open](#open) · [shared machines](#shared-machines) · [instruments and effects](#instruments-and-effects) · [Livecut Redux](#livecut-redux) · [background jobs](#background-jobs) · [Afterbar](#afterbar) · [Stage](#stage) · [website](#website) · [release tooling](#release-tooling) · [checked and sound](#checked-and-sound) · [what was not checked](#what-was-not-checked) · [keeping this true](#keeping-this-true)

## Issues, by impact

Ranked by what the fault costs a player, then by how many products share it and how easily it is reached.

| Issue | Harm | Reach | Status |
|---|---|---|---|
| [SM-1](#sm-1-undo-redo-and-ab-during-an-open-edit) Undo, Redo and A/B during an open edit | The sound from before the edit is gone for good | Every editor on the shared model, and Livecut Redux | Fixed |
| [SM-2](#sm-2-notes-that-hang-and-notes-that-die) Notes that hang, and notes that die | A sound nobody holds, which in one case even All Notes Off could not stop | HBA-3X12, Cutline, Nitride, Vitrelith, Kymogram, Varactor, HBA-G96, HBA-2X9, Hatflux, Tract Form, Torus Glide, Subprint | Fixed |
| [SM-3](#sm-3-a-session-restored-off-the-message-thread) A session restored off the message thread | The editor reads the undo history while another thread replaces it. In Hitglide one session's audio is saved into another. In HBA-G96 two threads write one sample | Every plug-in | Fixed |
| [SM-4](#sm-4-afterbar-loses-undo-steps-and-paid-results) Afterbar loses undo steps and paid results | One Undo empties the history. A finished, paid request can disappear | Afterbar | Fixed |
| [SM-5](#sm-5-livecut-redux-lets-go-when-the-host-loops) Livecut Redux lets go when the host loops | A latched pad stops, and Hold drops out, on every pass of a loop | Livecut Redux | Fixed |
| [SM-6](#sm-6-one-key-on-two-channels) One key on two channels | The first note-off releases a key that is still down | Twelve effects | Fixed |
| [SM-7](#sm-7-exports-and-imports-that-hand-over-the-wrong-thing) Exports and imports that hand over the wrong thing | A loop at the old tempo, the previous kit, or nothing at all with no message | Torus Glide, Phase Weld, Subprint, Kindred, Isotidal, Kick Stencil, Kymogram, HBA-3X12, Tract Form, Strike Body | Fixed |
| [SM-8](#sm-8-stage-takes-that-lose-their-sound) Stage takes that lose their sound | A recording whose file says it is empty, or whose sound runs early | Stage, in development | Fixed |
| [SM-9](#sm-9-presses-that-never-let-go) Presses that never let go | A pad or a host gesture stays held until the editor closes | Cutline, Kindred, Hitglide, and the shared audition pads | Fixed |
| [SM-10](#sm-10-hitglides-stutter-is-silent-or-endless) Hitglide's Stutter is silent or endless | Two settings that make no sense together never sounded, or never stopped | Hitglide | Fixed |
| [SM-11](#sm-11-release-tooling-that-sticks-or-misleads) Release tooling that sticks or misleads | A publish that can't finish, a false alarm, an old version on top of the buyer's list | Releases | Fixed |
| [SM-12](#sm-12-website-failures-nobody-sees) Website failures nobody sees | A signup that failed looks sent | Website | Fixed |

## The bugs

### SM-1 Undo, Redo and A/B during an open edit

**Broken invariant.** One edit is one undo step, and the sound from before it can always be reached by Undo. The host gets one gesture begin and one end per parameter.

**Cause.** `restoreParams` and the history knew nothing of a gesture still open, and three kinds of edit (the matrix, a curve, a pattern) never counted as open at all.

| Bug | How it is reached | Evidence before the fix |
|---|---|---|
| Undo mid-drag loses a sound | 1200 → 600 by an edit, drag to 400, Cmd+Z, let go at 250. The next Undo gives 1200 | By run: 600 was in neither direction, and the host heard begin, begin, end, end |
| The same with a route, a curve, Cutline's grid or Kindred's pattern | Undo or A/B while painting or dragging | By run |
| A held control that Undo skips swallows another's step | Hold Hitglide's FIRE, move a knob | By run, with a parameter the history leaves out |
| A preset and the rest of a drag share a step | Load a preset or step to the next while holding a control. Also reproduced by injecting a preset during the second press of a Kick Stencil double-click | By run |
| A flick joins the next edit | Flick one tape, drag another before the first rests: one Undo reverts both | By run |
| A curve drag overwrites a new preset | The host changes program while a Motion point is dragged: the next move writes the old curve over the new one | By run |

**Fix.** A preset selection closes the current step and resumes any held edit from the new preset. Kick Stencil keeps the second press in the first press’s step until interrupted. `ParameterGestureModel` (`modules/plugin-host/include/hba/host/parameter_gestures.h`) counts only edits the history records. `moveThroughHistory` closes the step, moves, then `History::resume`s the edit, so what the hand moves from there is a step of its own. `glide` ends a coasting control when another edit begins. `openEdit` and `closeEdit` keep the matrix, a curve and a pattern open or closed, however many presses ask. The curve editor lets go of a curve it did not write.

**Tests.**
- `modules/plugin-host/tests/UndoTests.cpp`, which every product runs: "A preset during a drag…", "Undo pressed while a control is held…", "Undo pressed while a route or a curve is dragged…", "An edit begun while a flicked control still glides…", "A control the history leaves out…"
- `modules/visage-ui/tests/OpenGestureTests.cpp`: the flicked tape and the replaced curve
- `modules/core/tests/HistoryTests.cpp`: "An edit resumed after Undo…"
- Cutline's and Kindred's own painted-stroke cases
- "A matrix or curve edit that never closes, or closes twice…" passes on the old code too. It guards the new flags and proves no old bug.

### SM-2 Notes that hang, and notes that die

**Broken invariant.** Every sounding note has a key, a pedal, a latch or an audition behind it. Letting go of one never silences another.

| Bug | How it is reached | Evidence before the fix |
|---|---|---|
| HBA-3X12: a latched chord never ends | HOLD a chord of three or more with the arp on, then load a preset, Undo or A/B to one with the arp off and Voice on Mono or Legato | By run: 0.25 peak five seconds after HOLD went off, and the same after All Notes Off. Eleven factory presets have the arp on in Poly, eighteen have it off in Mono or Legato |
| Cutline: a roll never ends | Keys on Roll, hold a key, turn Pad MIDI on, let go | By run: still 0.15 ten seconds after the key |
| A Touch Play chord and the keyboard take each other's notes | Hold a key the chord also plays, then end either | By run in Nitride, Vitrelith, Kymogram and HBA-G96 |
| HOLD stays lit over silence | All Notes Off while a chord is latched, or a Voice change in Kymogram, Vitrelith and Varactor, or Varactor's Seq/Arp turned off | By run in seven synths |
| HOLD stays lit over silence, again | The host resets the plug-in or prepares it again. A VST3 is reset when its host stops processing, an Audio Unit when its host asks | By run in ten instruments. In Torus Glide and Subprint only the reset did it |
| HBA-2X9 goes back to a key nobody holds | In Mono or Legato, hold a key while the host prepares again or Quality changes, then play and let go of another | By run for the new prepare: a voice still sounding a second later. By reading for Quality, which calls the same function |
| Hatflux: the Top-Loop runs with no key down | The same key pressed twice and let go once | By run |
| A pedal is still down after the host prepares again | Pedal down, `prepareToPlay`, pedal lifted meanwhile | By run in Nitride, Vitrelith, Kymogram, HBA-G96 and HBA-2X9, where a key struck and let go then rang on at 0.71. JUCE's VST3 wrapper resets first, which hides it there |

**Fix.** The touch chord is an owner of its own (`kAudition`), never channel 1. All Notes Off lets go of MIDI's notes and leaves a chord latched on screen playing, as HBA-3X12, Tract Form, Isotidal and Subprint already did. What the editor holds is kept apart from what sounds, so a reset or a new prepare starts the chord again, as Isotidal and HBA-G96 already did. HBA-2X9 resets its engine as it prepares, as every sibling does. HBA-3X12 forgets its touch only when the arp does not hold the keys. Cutline ends a roll before it asks whether the note is a pad. Hatflux keeps the keys, not a count of events.

**What a player may notice.** The sustain pedal and poly aftertouch no longer reach a touch chord in Nitride, Vitrelith and Kymogram. In Poly, a key the chord already sounds takes a voice of its own, so it is louder.

**Tests.** "A held touch chord plays through a host's reset…" (`modules/plugin-host/testing/include/hba/host/held_touch_probe.h`) in every instrument whose touch plays notes; "Nothing let go in a bypass, or held at a reset or a new prepare, sounds on" (`modules/plugin-host/tests/RenderTests.cpp`) in every product but Afterbar, Kindred and Stage; "A key or a pedal held as the engine is prepared again…" (`products/hba-2x9/tests/engine/EngineTests.cpp`); "A Touch Play chord and the keyboard each hold their own notes" and "A sustain pedal held into a re-prepare is up after it" in each synth; "All Notes Off lets go of the keyboard and leaves Touch Play sounding" and "The Top-Loop runs while a key is down…" (`products/hatflux/tests/engine/TruthTests.cpp`); "A held touch chord ends with HOLD whatever a preset, Undo or A/B does…" (`products/hba-3x12/tests/engine/ArpeggiatorTests.cpp`); "Pad MIDI turned on under a held Roll key…" (`products/cutline/tests/engine/PlayTests.cpp`).

### SM-3 A session restored off the message thread

**Broken invariant.** The undo history and the picked preset belong to the message thread. A restored session holds nothing of the one before it.

| Bug | How it is reached | Evidence before the fix |
|---|---|---|
| The history and the picked preset are reset on the host's thread | A host calls `setStateInformation` off the message thread with the editor open | By run: the reset happened on the calling thread, in all 31 processors. The crash or torn read it allows is by reading |
| Hitglide saves one session's hit into another | Open a session saved with Freeze on and no hit, over an instance holding one. Save | By run: 75,577 bytes saved against 8,927 |
| HBA-G96: a load and a restore write the engine's sample slot together | The player loads or clears a sample while the host restores on a thread of its own | By run: 400 loads and restores counted as 200, on every run. The slot takes one writer |
| The host's preset menu loads the wrong preset | The bank is read again while the menu is open, and every index after a new file moves | By reading. The test covers the new lookup, which the old code did not have |

**Fix.** `SessionProcessor::sessionRestored` runs once per restore, and `StudioProcessor` resets both on the message thread. No product does it for itself, which the repo rule `processor_session_reset_hits` holds. Hitglide's `forgetHits` clears the hits when a frozen session brings none. The menu finds its preset by name (`presetStill`). HBA-G96's `SampleStore` holds one lock from reading the session's sample to publishing it, so what plays is also what is saved.

**Tests.** "A session starts with no undo step and no preset picked…" and "A session loaded while a control is dragged…" (`modules/plugin-host/tests/UndoTests.cpp`); "A session loaded on a host's own thread is saved back as it was…" (`modules/plugin-host/tests/MidiLearnTests.cpp`); "A session saved with Freeze on and nothing caught…" (`products/hitglide/tests/plugin/PluginTests.cpp`); "A sample loaded while the host restores a session on its own thread…" (`products/hba-g96/tests/plugin/PluginTests.cpp`); `modules/visage-ui/tests/PresetMenuTests.cpp`.

### SM-4 Afterbar loses undo steps and paid results

| Bug | How it is reached | Evidence before the fix |
|---|---|---|
| One Undo empties undo and redo | MIDI out on Focus, choose a clip it can't send, Undo | By run: three tempo edits, one Undo, then `canUndo` and `canRedo` both false |
| A paid analysis disappears | Close the window while its review is open | By run: reopened with nothing to review and nothing to recover |
| A second recovered take replaces the first | Two requests, each overtaken by a host recall | By run: only the second was offered |
| A preview can't be stopped or started under bypass | Bypass the plug-in with a preview playing | By run: the button said Stop beside "Preview stopped." |
| The account says it holds a key the vault does not | The key removed by another plug-in format before the first request | By run: three attempts, three failed reads |

**Fix.** `Book::amend` changes the song in place without clearing its history. Recovered takes are a queue. A review waits on the processor until it is answered. The preview rests at the message thread's word. Undo and Redo hold the processor state lock through output selection and song amendment, then notify the host outside it. `Account::key` asks whether the key exists whenever it has not read it itself.

**Tests.** `products/afterbar/tests/ClipTests.cpp`, `products/afterbar/tests/ComposerTests.cpp` and `products/afterbar/tests/AccountTests.cpp`: the five cases tagged for these.

### SM-5 Livecut Redux lets go when the host loops

| Bug | How it is reached | Evidence before the fix |
|---|---|---|
| A latched pad stops, and its next press turns it on instead of off | The host loops, seeks or stops | By run, for each of the three |
| Hold drops out for a bar or more at every wrap, and never starts in a one-bar loop | Hold on, host looping | By run: held 0%, 50% and 75% of loops of one, two and four bars |
| A bar tile clicked under bypass plays when the bypass ends | Click a tile while bypassed | By run: silent for 10 s, then 0.5 with nothing clicked |
| A cut-off bar is marked complete | A slow bar above 192 kHz | By run: 4.35 s kept of a 5 s bar at 352.8 kHz |

**Fix.** `PhrasePads` keeps what the player latched when the transport moves, as `PadGate::resync` already did for Cut. `StreamResources::appendContext` tells a loop's wrap from a seek, and `WetHold::loopedBack` carries on over it. A stopped Mode swap keeps manual pad and Cut latches. All Notes Off releases both, even across a delayed swap. A seamless whole-bar wrap keeps the spectral stream warm. Both bypass paths discard a waiting tile. `RollingBarCapture` remembers that it cut a bar.

**Decision.** The 0.4.0 notes say that looping drops held audio. The help text now shipped promises that Hold loops "in time with the host until off", and a one-bar loop could never keep that. So a loop is seamless. A stop, a seek or a change of meter still lets go.

**Tests.** `products/livecut-redux/tests/plugin/PluginTests.cpp` ("A latched pad survives…", "All Notes Off lets a latched pad go…", "Hold goes round the host's loop…", "A bar tile clicked under the host's bypass…"), `products/livecut-redux/tests/CaptureTests.cpp` ("A bar longer than the capture can keep…").

### SM-6 One key on two channels

**Broken invariant.** A key is up once every channel holding it has let go.

An MPE controller, or two tracks playing one effect, can hold one pitch on two channels. Backplane, Phase Weld, Peak Mantle and Resolvent counted presses, so a repeated note-on left a key down for good. The other eight kept one entry per pitch, so the first note-off released a key still held. Lumenverb's gate fell silent (0.289 → 0) and Sendust's choke lifted (0 → 0.242) with the key down. Skewline also replayed its Envelope on a stray note-off.

**Fix.** `hba::dsp::HeldKeys` (`modules/dsp/include/hba/dsp/note_stack.h`) keeps, for each key, the set of channels holding it. The twelve effects below use it. Hitglide and Torus Glide also use it for ordinary MIDI. Their processor tests play the same pitch on channels 1 and 16 and release them in both orders.

**Tests.** "A key is down until every channel holding it lets go, and a stray release changes nothing", from `modules/plugin-host/testing/include/hba/host/held_keys_probe.h`, in Backplane, Diptych, Drive Braid, Lumenverb, Orbit Tension, Peak Mantle, Phase Weld, Pole Field, Resolvent, Sendust, Skewline and Stage. It failed in all twelve before. Stage's failure was at least partly the probe's own: its host stood still, and Stage's lanes rest while nothing plays. The probe's host has rolled since, and unfixed Stage was not run again. `modules/dsp/tests/VoiceTests.cpp` covers `HeldKeys` itself.

### SM-7 Exports and imports that hand over the wrong thing

**Broken invariant.** What is offered as ready was made from what is set now, and a request that is dropped says so.

| Bug | How it is reached | Evidence before the fix |
|---|---|---|
| Torus Glide drags out a loop at the old tempo or sample rate | Bounce at 172, change the host to 120, drag | By run: the 0.698 s file was still offered as ready |
| Phase Weld: an offline render gives a track's Peer Bus to another sender | Two senders on one bus, then an export, Mutate or a library print | By run: the key read sender A before one render and sender B after |
| Subprint: automation cancels every bounce | Bounce while any parameter is automated | By run: 0 of 5 finished, against 5 of 5 with nothing moving |
| Kindred: "Kit folder" drags out the previous kit | Export, change the kit, ask again while it builds or with audio stopped | By run |
| Isotidal: an Undo drops a running import | Undo any control during "Analysing…" | By run, for Undo, Redo and A/B |
| Kick Stencil: a click on HIT or LOOP is ignored | Click one while the other renders | By run, in either order |
| Kymogram: a loaded file is not the source | Close the editor while it loads | By run: loaded, with Source still on the old one |
| A drag of a file since deleted does nothing | The system empties the temporary folder, or another copy of the plug-in clears old exports. Then drag | By run in Torus Glide, Subprint, Kick Stencil, HBA-3X12, Tract Form and Strike Body |

**Fix.** Torus Glide's file is keyed by its tempo and rate as well. An offline Phase Weld engine (`EngineUse::offline`) never touches a bus. Subprint's bounce goes stale only once a change has held for 150 ms, as its siblings' do. A refused kit export offers nothing. An Undo leaves an unchanged image alone. The later of Kick Stencil's two exports replaces the first. Kymogram remembers the load but leaves a later program's Source selected. Isotidal keeps a pending analysis in the processor until an editor can apply it. A missing file is rendered again.

**Tests.** In each product's `tests/plugin/PluginTests.cpp`:
- Torus Glide: "A loop bounced at another tempo or sample rate…"
- Phase Weld: "Mutate measures its variations without taking a track's Peer Bus", and "A bounce rendered between two blocks of a track…" in its engine tests
- Subprint: "Automation never cancels a bounce; a change that holds makes it stale"
- Kindred: "A kit export that is refused offers no folder of an earlier kit"
- Isotidal: "An import lands through an Undo, Redo or A/B that leaves the image alone"
- Kick Stencil: "An export asked for while the other one renders is made"
- Kymogram: "A sample loaded as the editor closes is the source when it opens again, once"
- the missing file: "Dragging a loop whose file is gone…", "Dragging a bounce whose file is gone…" and their like

### SM-8 Stage takes that lose their sound

| Bug | How it is reached | Evidence before the fix |
|---|---|---|
| A second Record orphans the first take | The page reloads while recording, then Record | By run in the hub: 384,044 bytes under a header that said 0 |
| A gap shifts the rest of the take | The plug-in's connection drops and returns | By run: the sound after a gap of 2048 frames came 2048 frames early. A cut inside a frame swapped left and right |
| A reloaded page forgets the take | Reload while recording | By run in the app: no running clock, and no way to finish |
| A crash leaves a take whose header says it is empty | Kill the app while recording | By run |
| A note never ends in the picture | A note-off lost with the connection, or refused by a full ring | By run: held 18 s later |
| Export and the Claude check can't be stopped | A scene that never ends its frame | By run: still going 5 s after the stop |
| The first of two sets opened quickly wins | Open a slow set, then another | By run in the app |

**Fix.** What starts or ends a take waits its turn, and a new take finishes the open one first. The header says "to the end of the file" until the take closes. Missing sound is written as silence. The plug-in's list of held notes ends any it does not name, and a refused note-off is kept and sent first. A stop reaches an export and a check.

**Tests.** `products/stage/app/tests/hub.test.mjs`, `products/stage/app/tests/job.test.mjs`, `products/stage/app/tests/link.test.mjs`, `products/stage/app/tests/agent.test.mjs`, `products/stage/tests/plugin/ScreenLinkTests.cpp`. The app itself is driven by `products/stage/app/tests/lasts.mjs` and `products/stage/app/tests/faults.mjs`, which CI does not run.

### SM-9 Presses that never let go

**Broken invariant.** Every press ends in one release, and a release ends what its press began.

| Bug | How it is reached | Evidence before the fix |
|---|---|---|
| Cutline's PLAY pad, grid, lanes and kit keys keep a lost press | Cmd+Tab or a host dialog with the mouse down: Visage cancels the press and names no button | By run for the pad (three host gestures left open) and the grid (the next stroke painted the old lane). The other two by reading |
| Kindred: a pad held from the keyboard plays on | Hold Return on a Gate or Loop pad, press Tab | By run, up to the lost focus. That the key release goes elsewhere is by reading |
| Hitglide's start handle ends another parameter than it began | Automation sets Start Rate while its handle is dragged | By run: two host gestures left open |
| A finger resting on an audition pad cuts it off | Hold a pad for half a second on a touch screen | By run: heard "on", "off" |

**Fix.** A release guard lets a cancelled press through, held by the repo rule `cancelled_release_hits`. Kindred's pad lets go when it loses focus. Hitglide's handle remembers what it began. The audition pads say that they sound (`HeldPress`).

**Tests.** The editor scripts `products/cutline/tests/ui/scripts/lost-press.txt`, `products/kindred/tests/ui/scripts/pad-key-focus.txt` and `products/hitglide/tests/ui/scripts/start-handle-automated.txt`, and "A finger resting on an audition pad…" (`modules/visage-ui/tests/FingerTests.cpp`).

### SM-10 Hitglide's Stutter is silent or endless

Trigger on Audio with Shape on Stutter launched a phrase and stopped it in the same sample, because no key was held (by run: 0 hits in 8 s, against 336 to 432 for the other shapes). An Auto Bar Stutter, once launched, never stopped (by run: 69 and 72 hits in two beats that should be silent). The second was found by the test for the first.

**Fix.** The engine remembers whether a key, Fire or Latch started the phrase. Only then does letting go stop a Stutter. Any other plays its length. No factory preset uses either combination.

**Tests.** `products/hitglide/tests/engine/EngineTests.cpp`: "A hit plays its whole phrase in every shape…", "An Auto Bar Stutter rolls in its own part of the cycle…".

### SM-11 Release tooling that sticks or misleads

| Bug | How it is reached | Evidence before the fix |
|---|---|---|
| A publish can never finish | The answer to the last request is lost after GitHub applied it. Every re-run stops at "Expected exactly one private draft" | By run, against a fake |
| An older version goes to the top of the buyer's list | An older draft, or an older bundle's failed job, delivered after a newer one | By run |
| A false "main is red" | A build failed for want of a runner, and the request for its jobs fails | By run |
| An alarm's change is never told | The issue is edited, then its comment fails | By run |
| Killing `build_slot.py` frees the slot while its build runs on | SIGKILL or SIGQUIT | By run |
| A half-uploaded index turns payload reuse off | The upload of the index is cut off | By run against a fake that answers 404. What GitHub answers is not known |
| One 429 from Polar files a store issue | A single rate limit | By run: 26 problems from one answer |

**Fix.** `publish.py` finishes a release its own lost request made public, and only checks it. `arranged` never lists a version above a newer one of its series. A build whose jobs can't be read says nothing about main. The comment goes before the edit. The build holds the slot's lock itself. A 429 from Polar is asked again. One that reached the site is reported as a check that could not be made, since the site keeps it for a minute.

**Tests.** `factory/release/test_publish.py`, `factory/release/test_archive.py`, `factory/release/test_store.py`, `factory/release/test_queue_status.py`, `factory/release/test_store_watch.py`, `factory/release/test_payloads.py`, `factory/quality/test_build_slot.py`.

### SM-12 Website failures nobody sees

| Bug | How it is reached | Evidence before the fix |
|---|---|---|
| A failed signup looks sent | Type in the emptied field while the first address is sending | By run, in Chromium |
| The monthly draft is made twice, reported missing, or skipped | The cron is delivered twice, Resend's answer is lost, or it fails once | By run, against a fake |
| The Pole Field lesson shows playing and is silent | Stop, then Play within about 20 ms, in WebKit | By run in Playwright's WebKit |
| The email page says "nothing was changed" when something may have been | A step after the contact was written fails | By reading. Wording only, no test |

**Fix.** The form names the address that failed and offers it back. The draft carries the month in its name and is looked for before it is made, once more after a failure. The lesson always resumes.

**Tests.** `web/tests/browser/email-list.spec.ts`, `web/tests/email-list.test.ts`, `web/tests/browser/field-guide.spec.ts`.

## Open

Reachable, and left as they are. The reason is given for each.

| What | Evidence | Why it is left |
|---|---|---|
| A person's address deleted by hand in Resend comes back with the next daily run, for three days after an order | By run | Unsubscribing lasts and deleting does not. Remembering who was deleted means storing them. Unsubscribe first, delete after three days |
| `subscribed` is not counted when Resend's answer is lost | By run | Analytics only. The address joins the list |
| Holding a finger still on Kindred's pads, Sendust's perform pads, Hitglide's FIRE or Cutline's PLAY pad opens a menu and cuts the sound | By reading | None has an iPad app yet. Each menu is reached only that way by touch, so it is a choice for that app |
| With every voice in use, a new key can take one from a latched chord | By run, 12 voices in use | Something has to give way, and the quietest and oldest goes first |
| Stage: the page's clock after the Mac sleeps | Simulated resume passed | A real sleep and wake remain to check |
| Livecut Redux's Hold, pressed again soon after its release, replays the earlier phrase | By run | Documented in the 0.4.0 notes |
| Removing the last Afterbar with a vault prompt open may block the message thread | By run, with a simulated 300 ms vault wait | The worker must finish before its plug-in can unload |
| Skewline's Key glides to centre on every release, and Diptych, Pole Field and Drive Braid hold it | By run, releasing key 84 | To be decided by ear |
| Varactor's pedal does not hold arp or sequencer keys outside MPE, and it ignores a 17th key | By run | A difference from HBA-3X12, not a hang |
| HBA-3X12 and Tract Form forget keys still held when the host stops with the arp or pattern on | By run | Press again |
| Menu callbacks and typed values that outlive their control, a mouse drag while the editor closes, MIDI learn cancelled as a controller arrives | Suspected | No trigger found |

## Shared machines

### A finger or the mouse on an editor

`modules/visage-ui/src/touch_router.cpp`. Message thread.

**Invariants.** One finger a control, unless it is a `TakesFingers`. Every press ends in one release, cancelled if it was taken away. A cancelled press commits nothing.

| From | Event | Guard | To |
|---|---|---|---|
| none | down | a menu is open | on the menu; outside it, the menu closes |
| none | down | the control is pressed already | ignored |
| none | down | | pressing: focus, enter, move, down |
| pressing | the press sounds | `HeldPress::sounds` | pressing, and no menu will open |
| pressing | move | | dragging |
| pressing | half a second still | may open | cancelled release, then the control's menu |
| pressing, dragging | the control is hidden | | cancelled release, let go |
| pressing, dragging | the control is removed | | forgotten; its destructor ends its gesture |
| pressing, dragging | up / cancelled | | released / released and cancelled |

A mouse that loses the window sends the control a cancelled release whose button is None. A guard that compares buttons must let it through.

### A host gesture and its undo step

`modules/plugin-host/include/hba/host/parameter_gestures.h`, `modules/plugin-host/include/hba/host/studio_plugin_model.h`, `modules/core/include/hba/core/history.h`. Message thread.

**State.** `held_` counts the holders of each parameter. `gliding_` marks one the hand has let go of. `depth_` counts open edits that the history records. `pushed_` says a step was recorded, and `History::resumed_` holds the sound an interrupted edit starts again from.

**Invariants.**
- One host begin and one end a parameter, however many controls hold it.
- One edit, one step. A step that ends where it began goes.
- The sound before an edit can always be reached.
- An edit of a kind (the matrix, a curve, a pattern) is open or closed, never counted.

| From | Event | Guard | To |
|---|---|---|---|
| resting | begin | the history records it | step recorded, open, host begin |
| resting | begin | it does not | host begin only |
| open | begin, or a joined begin | | one deeper; host begin if nobody held it |
| resting | nudge | the same parameter within 450 ms | joins the last step |
| open | flick | | gliding, gesture still open |
| gliding | another recorded edit begins, or it comes to rest | | ended first |
| open | end | the last holder | host end |
| open, one deep | end | nothing changed | step dropped |
| open | Undo, Redo, A/B | | step closed, sound restored, edit resumed from there |
| resumed | end | something moved / nothing did | a step of its own / none, and Redo is kept |
| open | preset loaded | | the preset's step takes in the rest of the edit |
| any | model destroyed | | every held parameter ended once |

### Controls that hold a gesture open

`modules/visage-ui/src/kit/controls.cpp`, `modules/visage-ui/src/kit/motion.cpp`, `modules/visage-ui/src/kit/matrix.cpp`, `modules/visage-ui/src/kit/mapping.cpp`, `modules/visage-ui/src/kit/graph.cpp`.

**Invariant.** A drag writes only to what it started on.

| Control | States | When what it holds is replaced |
|---|---|---|
| Tape | idle → dragging → gliding → idle; depth drag; typing | a new value or another edit ends the glide; a replaced route ends the depth drag |
| Matrix bar, response editor | idle → dragging | lets go |
| Curve editor | idle → dragging, painting or drawing a line | lets go, writes nothing more |
| Graph, drag pad | one hold a finger, its parameters fixed at the press | |

### Touch Play

`modules/visage-ui/include/hba/kit/touch.h`. **Invariant.** Every "on" gets one "off".

| From | Event | Guard | To |
|---|---|---|---|
| silent | press | Touch Play on | sounding |
| sounding | up or cancelled | HOLD off | silent |
| sounding | up or cancelled | HOLD on | held |
| sounding | Touch Play goes off | | silent |
| held | press | | sounding, with no second "on" |
| held | HOLD off | | silent |
| any | destroyed | | silent |

Hatflux, HBA-2X9, HBA-3X12, HBA-G96, Hitglide, Isotidal, Kymogram, Nitride, Subprint, Torus Glide, Tract Form, Varactor and Vitrelith use it. Cutline, Kick Stencil, Kindred, Livecut Redux, Orbit Tension, Phase Weld, Sendust and Strike Body keep holds of their own.

### Audition pads and drag-out

`modules/visage-ui/src/kit/play.cpp`.
- **Pads.** Resting → held by a button or a finger → resting. Resting → held by Return → resting when the key comes up or the focus goes.
- **Drag-out.** Resting → pressed → dragging. It lets go before the system takes the drag.

### A session

`modules/plugin-host/include/hba/host/session_processor.h`, `modules/plugin-host/include/hba/host/studio_processor.h`. The host's thread, then the message thread.

**Invariants.** `restoreSession` has restored everything the host may save again before it returns. The history and the picked preset change only on the message thread.

| From | Event | Guard | To |
|---|---|---|---|
| any | restore | not this product's, or damaged | unchanged |
| any | restore | on the message thread | restored, history and picked preset empty |
| any | restore | on another thread | restored, reset pending |
| reset pending | the message thread runs | | history and picked preset empty |
| reset pending | restored on the message thread | | the pending reset is cancelled and done at once |

### Presets, saving and dialogs

- **The bank** (`modules/plugin-host/include/hba/host/studio_preset_bank.h`): the picked preset is an index with a name to check it by. `shownPreset` trusts the index only while the name agrees. `presetStill` finds a menu's row again after the bank was read anew.
- **A host's program change** (`modules/plugin-host/include/hba/host/host_programs.h`): each pick takes a ticket, and only the newest is applied.
- **Saving** (`modules/plugin-host/core/include/hba/host/preset_save.h`): idle → naming → replacing or failed → idle. An answer counts only in its own step, and Replace checks that the file is still the one asked about.
- **Dialogs** (`modules/plugin-host/include/hba/host/studio_dialog.h`): one open, the rest queued. An owner that goes drops its answers.

### MIDI learn

`modules/core/include/hba/core/midi_learn.h`, `modules/plugin-host/include/hba/host/midi_learn.h`. The audio thread decides through atomics. The message thread tells the host.

| From | Event | To |
|---|---|---|
| idle | Learn in a menu | waiting |
| waiting | the first controller | learned |
| waiting | click, Esc, editor closed, session loaded | idle |
| learned | its controller moves | the parameter moves before the block reads it; one host gesture a burst |
| learned | Forget | idle |

### Shared pieces of the engines

| Piece | States | Invariant |
|---|---|---|
| `NoteStack` | the notes held, in order | one entry a pitch; a second press moves it to the top |
| `HeldKeys` | for each key, the channels holding it | up once the last lets go; a stray release changes nothing |
| `MemberNotes`, `MemberPedals` | (note, channel) in order; a master and 16 member pedals | a panic on MIDI leaves `kAudition` alone |
| `Adsr` | idle, attack, decay, sustain, release | only release reaches idle |
| `TransportRun` | moved on, jumped | allows for a tempo change inside the block |
| `PlayedMidi` | a queue from the editor | a lost message silences its notes |
| `SampleExchange` | four slots | one producer at a time, one audio thread |
| `StateMailbox`, `TailMemo` | sequence counters | a reader never keeps a torn value |

## Instruments and effects

Engine files are `products/<product>/engine/src/engine.cpp` unless one is named.

### Keyboard synths

HBA-3X12, Tract Form, Isotidal, Nitride, Vitrelith, Kymogram, HBA-G96, Varactor, HBA-2X9 and Subprint.

**Invariants.** Every held voice has a key, a pedal or an audition behind it. In Mono, the voice plays the newest key still down. With every key, pedal and touch up, the output falls silent. The keyboard and the touch chord never own the same note.

| From | Event | Guard | To |
|---|---|---|---|
| free | note-on | Poly | held: the voice already on that key, else a free one, else the cheapest to take |
| any | note-on | Mono or Legato | the one voice held, the key on the stack |
| held | note-off | a pedal holds it | sustained |
| held | note-off | Mono, another key down | held on that key |
| held | note-off | otherwise | releasing |
| sustained | pedal up | no other pedal holds it | releasing |
| held, sustained | Voice crosses between Poly and Mono | | releasing, stack cleared; a latched touch chord starts again |
| held, sustained | All Notes Off | the note is MIDI's | releasing |
| held | All Notes Off | the note is the touch chord's | held |
| any | the host resets or prepares | | free, pedals up; a latched touch chord starts again |
| releasing | the envelope ends | | free |

Kymogram keeps the lead and its fallback key on Mono ↔ Legato. Varactor restores physically held keys when switching from Mono or Legato to Poly or Para, up to its voice limit. Subprint has its pad and drone as a gate beside the keys.

### The arpeggiator and patterns

`products/hba-3x12/engine/src/arpeggiator.h`. Tract Form's pattern has the same shape without a latch.

**Invariants.** Each key it holds is down, pedalled, latched or an audition. At most one note it made is sounding.

| From | Event | Guard | To |
|---|---|---|---|
| any | press | latched, nothing down, no pedal | the old chord dropped, this key held |
| key down | release | latch or pedal | kept |
| key down | release | neither, or an audition | gone |
| kept | pedal up or latch off | the other does not hold it | gone |
| note on | the gate ends, its key goes, or a restart | | note off |
| on | the arp turned off | | its note off; keys down are played directly |
| on | the host stops | | MIDI's keys gone, auditions stay |
| on | jump, loop or start | | step 0 |

### Varactor's sequencer

`products/varactor/engine/src/sequencer_runtime.h`. States: stopped, running, with the keys held, the latched pool and the notes on.

| Event | To |
|---|---|
| key down | held; a latched pool starts again if nothing was held |
| key up | not held; the pool follows unless latched |
| the host stops with nothing held | pool dropped, notes off |
| turned off, or the pool empties | notes off, stopped |
| All Notes Off | MIDI's keys and notes gone; the touch chord stays |

### Drums

| Product | States | Invariant |
|---|---|---|
| Hatflux | Groove off, Top-Loop, Latch-Loop; a voice rings, chokes or is free | Top-Loop runs while a key or the touch is down, or the host plays |
| Cutline | keys held, latched and rolling; a pad program; notes sent | every note sent gets its note-off; a roll ends with its key, whatever Pad MIDI says |
| Kindred | each pad has a mouse, a beat and a MIDI layer; one-shot, gate or loop | the newest channel owns the pad; a host-following beat survives a panic |
| Kick Stencil, Strike Body | one-shots; choke none, mono or split | a note-off does nothing, by design |

Cutline:

| From | Event | Guard | To |
|---|---|---|---|
| none | note-on | Slice | held; the latch starts again if nothing was held |
| none | note-on | Roll | rolling from the next line |
| held | note-off | pedal up | gone |
| rolling | note-off, All Notes Off, Keys leaves Roll, reset | | stopped |
| rolling | Pad MIDI turned on | the key is a pad's | stopped |
| playing | stop, start or jump | | sent notes ended, latches cleared |

### Hitglide

**Invariant.** A Stutter that a hand started stops with the hand. Any other phrase plays its length.

| From | Event | Guard | To |
|---|---|---|---|
| idle | a key, Fire or Latch | | phrase, gated |
| idle | an onset | Trigger is Audio | phrase, not gated |
| idle | the Auto Bar's window opens | | phrase, not gated |
| phrase | let go | Stutter, gated | idle |
| phrase | its length ends | a MIDI note is held | sustain |
| phrase | its length ends | | idle |
| sustain | the key and Latch are up | | idle |

**The caught hit** (`products/hitglide/engine/src/capture_ring.h`): live → frozen → live. A session with Freeze on brings its own hit or none.

### Torus Glide

One gate, the keys held, the pedal, five MPE lanes and the notes sent out. **Invariant.** Every MPE note-on sent gets a note-off. The processor cuts its slices so that the event buffer cannot fill.

### Effects with a key

Backplane, Diptych, Drive Braid, Lumenverb, Orbit Tension, Peak Mantle, Phase Weld, Pole Field, Resolvent, Sendust, Skewline and Stage. The gate is open while `HeldKeys` is not empty.

| From | Event | Guard | To |
|---|---|---|---|
| closed | note-on | | open |
| open | note-off | another channel holds that key | open |
| open | note-off | another key is down | open, on the newest |
| open | note-off | the last | closed |
| closed | note-off or All Notes Off | | closed, and nothing restarts |
| open | All Notes Off, reset | | closed |

Resolvent also latches the chord let go of within a short window. Prism Vein keeps held, sustained and latched sets, and a Freeze capture.

## Livecut Redux

`products/livecut-redux/src`. The audio thread unless noted.

### The stream

`products/livecut-redux/src/StreamResources.h`. Healthy or faulted, and a faulted stream is silent. An epoch is an unbroken run of the host's transport.

| Event | Guard | To |
|---|---|---|
| first input, start or stop, a jump, a changed Input Offset | | a new epoch |
| the song goes back | it had reached the loop's end, in the same meter | a new epoch, marked as looped. The spectral stream keeps its epoch on a seamless whole-bar wrap |
| a fault | | silent until the next prepare or swap of Mode |

### Phrase pads

`products/livecut-redux/src/engine/PhrasePads.cpp`. Trigger is Hold, Latch or Once.

**Invariant.** The pad a player latched plays until the player lets it go.

| From | Event | Guard | To |
|---|---|---|---|
| any | a pad pressed | not latched on it | queued |
| manual | the same pad pressed | Latch | release armed |
| manual | key up | Hold | release armed |
| queued | the Launch line | | manual |
| release armed | the Release line, or the pattern ends (Once) | | auto, or resting |
| manual, latched | a new epoch, a stop or a stopped Mode or Spectral swap | | manual |
| queued, or release armed | a new epoch or a stop | | not started / let go |
| any | All Notes Off, Trigger or pad mode changed | | resting |

### Hold

`products/livecut-redux/src/engine/WetHold.h`. **Invariant.** The held phrase is never written while it is heard.

| From | Event | Guard | To |
|---|---|---|---|
| recording | the phrase ends | whole, and not too long | ready |
| live | a bar begins | Hold on, ready | held |
| live | a bar begins | Hold on, nothing ready, the last bar whole | held on that bar |
| held | the loop wraps | | held |
| held | a stop, a seek, a new meter | | waiting, and the audio is dropped |
| held | a bar begins | Hold off | live, with a 5 ms fade |
| recording | storage is full | | too long |

### The rest

| Machine | States | Invariant or note |
|---|---|---|
| `PhraseCapture` | empty, recording, ready, interrupted, busy, too long | a slot is read only after it is leased |
| `RollingBarCapture` | idle, recording from a line, recording mid-bar, cut | a bar that was cut is never complete |
| `AuditionPlayer` (editor writes, audio reads) | idle, playing, tail | bypass drops what waits and what plays |
| `PadGate` | closed, open, armed, fading, with a latch | a moved transport keeps the latch |
| `Cutter` | pass-through, idle, waiting, cutting, restarting, error | a bar line at a loop's end is counted once |
| Mode (message thread, timer) | active, waiting to see the host, waiting for it to stop, waiting for the host to change latency, error | a stream built ahead is used only if its generation still matches |
| `Fracture` | off, waiting, playing, and four ways to end | an ended reader is silent until the next cut |
| Spectral stage | waiting, priming, ready, faulted | the first fault wins |
| Bar strip (editor) | live, frozen, selecting, dragging | a recording tile can't be pinned or dragged |
| Write next pass (editor) | idle, armed, recording | a preset change cancels it |

## Background jobs

### An exported WAV

`modules/plugin-host/include/hba/host/offline_export.h`. The message thread asks, one thread renders.

**Invariants.** Ready only for the newest generation. One render at a time. "Rendering" until the thread has ended. A file is written beside its name, then moved.

| From | Event | Guard | To |
|---|---|---|---|
| idle, ready | start | | rendering |
| rendering | start | | refused |
| rendering | invalidated | | rendering until the thread ends, then idle |
| rendering | done | the same generation | ready |
| rendering | nothing heard, an error or a throw | | failed |
| failed | the player asks again | | rendering |
| ready, failed | invalidated | | idle |
| ready | dragged | the file is there / is gone | ready / rendering again (Isotidal says it is missing) |
| any | destroyed | | cancelled and joined |

When a ready file is out of date is each product's own question:

| Products | Out of date when |
|---|---|
| Nitride, Hatflux, HBA-G96, Kymogram, Varactor, Vitrelith, HBA-3X12, Isotidal, Tract Form | the whole request differs from what is set, tempo and rate included |
| Kick Stencil, Strike Body, Torus Glide, Hitglide, Subprint | the sound has rested at something else; Torus Glide and Subprint also ask the tempo and rate |
| Backplane, Phase Weld | a quality change or a session |

### The newest request wins

`modules/plugin-host/core/include/hba/host/latest_render.h`. Resting, pending, running, with the last result kept. A new request replaces the one pending. A job that throws leaves the old result. The newest request reports failure until a new request clears it.

### Imports

| Product | Where the job lives | A newer load, or a session | A failure |
|---|---|---|---|
| Kymogram | the processor | a newer load retires the older one. A later preset keeps its Source | the old sample stays, the reason is shown |
| Isotidal | the processor, applied by the next open editor | retires it, unless the image did not change | the reason is shown |
| Hitglide, Kick Stencil, Pole Field, Subprint | none: loaded at once | | the old sample stays, the reason is returned |
| HBA-G96 | none: loaded at once, one load or restore at a time | the last to start is the one kept | the same |

### Subprint's prints

`products/subprint/plugin/src/PrintStore.cpp`. Idle, printing, ready, failed. **Invariant.** The print heard changes only when the whole new chain is made.

| From | Event | Guard | To |
|---|---|---|---|
| any | print, stack | | printing, the old print still heard |
| printing | an edit | rested 150 ms | the job replaced |
| printing | a job ends | more are missing / the chain is whole | the next / ready |
| printing | worker throws | current job | failed, last playable print kept, export unavailable |
| failed | edit or new print | | recompute the chain |
| any | step back, clear | | recomputed / idle |
| any | a session, or the host goes offline | | waits up to 30 s for the chain |

### Kindred's library and kit

`products/kindred/plugin/src/Browser.cpp`. **Invariant.** A result counts only if its ticket is the newest.

| From | Event | Guard | To |
|---|---|---|---|
| any | open a folder | | scanning, the older scan retired |
| scanning | done | sounds found / none | the new map / the old one, with a notice |
| scanning | cancel | | idle |
| any | a session | | every job retired, then recalled |
| a kit | a pad changed, or a new sample rate | | building |
| waiting for a scan, search, audition, build, sort, file or export | worker throws | newest request | stop waiting, report the failure and allow a retry |
| building | done | its ticket | the new kit, with an unavailable mark on each pad whose read failed |
| open map or Maps sheet | folder check completes | latest request | mark offline roots and their sounds, keeping playable pads |
| unavailable pads | Retry | no build in progress | check folders and build the same kit, reusing decoded pads |
| any | export the kit | output folder unavailable | failed, previous folder hidden until a new export succeeds |
| any | export the kit | not building, prepared | running → finished or error |
| any | export the kit | building, or audio stopped | refused, and nothing is offered |

### Phase Weld's Peer Bus

`products/phase-weld/engine/include/cd/field_bus.h`. Every instance's audio thread. **Invariant.** One sender owns a bus until it stops, and an offline render never counts its silence.

| From | Event | Guard | To |
|---|---|---|---|
| free | publish | | owned |
| owned | another publishes | | refused |
| owned | its owner lets go | | free |
| owned | silent past the limit | counted by a track that plays, not a render | free |

### Skewline's transform worker

`products/skewline/engine/src/engine.cpp`. None pending → pending → submitted → ready → crossfading. A result counts only if its generation and length match. If the worker is late, the audio thread does the work in slices.

## Afterbar

`products/afterbar`. The editor and processor are `Editor.cpp` and `Processor.cpp` there.

### The key

`products/afterbar/Account.h`, one a process. **Invariants.** Saved means the vault holds a key. Ready without `kept` lasts only for the session. Failed with `kept` means the vault holds a key that can't be read.

| From | Event | Guard | To |
|---|---|---|---|
| unknown, none, failed | look | | saved, none or failed |
| any | connect | keep it / not | ready, kept / ready |
| any | remove | the vault agrees / refuses | none / unknown |
| any but a key it read itself | a request | the vault holds none | none |
| unknown, saved, failed | a request | read / not | ready / failed, kept |

### A paid request

**Invariant.** One at a time, and nothing paid for is dropped.

| From | Event | Guard | To |
|---|---|---|---|
| idle | Generate or Analyse | | preparing → waiting → checking |
| checking | the first reply can't be used | review is on | reviewing → checking again |
| running | cancel | | cancelling → idle |
| running | done | the project is the same | the song changed, one undo step |
| running | done | the project was recalled meanwhile | at the end of the queue to recover |
| analysed | done, or the window reopened | | in review until answered |
| to recover | Recover take | | committed, and the next is offered |

### Recording

`products/afterbar/Capture.h`. **Invariant.** One thread owns the buffer.

| From | Event | To |
|---|---|---|
| idle | arm | waiting |
| waiting, recording | a block | writing, then back |
| waiting | the host stops | waiting |
| recording | the host stops, jumps or changes its grid | interrupted |
| recording | the end | ready, or why not |
| ready | taken | idle |
| any but writing | reset | idle |

### The song, its preview and MIDI out

- **Song** (`products/afterbar/Studio.h`): a pushed edit is a step. Choosing a clip is not. Undo and Redo step. A session clears both. When MIDI out can't follow, the song is amended and its history stays.
- **Preview** (`products/afterbar/Preview.h`): stopped → playing or looping → stopped. The message thread may rest it when no block will.
- **MIDI out** (`products/afterbar/MidiOut.h`): off, running, blocked, missing clock. Every note it started ends when it stops, and under bypass.

## Stage

`products/stage`, in development.

### The plug-in's link

`products/stage/plugin/src/ScreenLink.cpp`. The audio thread fills rings, a pump empties them every 2 ms.

| From | Event | To |
|---|---|---|
| no Screen | a try, at most one a second | connected |
| connected | a write fails, or blocks for 2 s | dropped |
| connected | a note-off could not be sent | kept, and sent when it can be |
| any | destroyed | the pump joined |

### A take

`products/stage/app/main/hub.mjs`. **Invariants.** One take at a time. Recording never replaces an existing file. Every take's file has a true header. Each frame of sound is at its own place.

| From | Event | To |
|---|---|---|
| idle | Record | recording under a fresh name if a file already exists |
| recording | Record | the first finished whole, then a new one |
| recording | sound missing | silence of the same length |
| recording | sound sent again | kept once |
| recording | Stop, or quit | finished |
| recording | the sample rate changes | that take's sound ends |
| recording | the disk fails | lost, and said so |

### Work in the Screen

| Machine | States | Invariant |
|---|---|---|
| Startup | remembered, fallback, new | Try the remembered set first. Stop at the first readable set. With no set files, restore the starter without replacing edited scenes. |
| Scene pads | space on the layer, full | New scenes fill the first free note from 60 through 127. A full layer still allows edits and cuts. |
| Set name | saved, editing | Escape discards the draft. Enter or leaving the field saves a changed, nonempty name. |
| Claude's job | idle, working, checking, done, failed, stopped | one at a time; a stop reaches the check too; a late job fills only its own draft |
| Export | idle, working, done, failed, stopped | settings stay fixed while exporting. Changing them clears the last result. A stop ends the export and a failure keeps the last video |
| Notes in the picture (`products/stage/app/engine/link.js`) | held, over | the plug-in's list of held notes ends any it does not name |
| The output page | live, rebuilding after 500 ms, doubling to 30 s | one timer |

## Website

`web`. Files are in `web/server` unless named.

### Buying

`web/server/checkout.ts`. **Invariants.** A redirect carries the nonce its checkout holds. A download link goes only to the browser that paid.

| From | Event | Guard | To |
|---|---|---|---|
| request | GET | not offered / not configured | 404 / 503 |
| request | GET | | creating |
| creating | Polar answers / fails | | redirect and a cookie named for this checkout, independent of other tabs / 503 |
| thanks | load | the nonce differs, or it is unpaid | thanks, with no product |
| thanks | load | it matches | the product, with a direct link where the customer is new, else the portal |

### The email list

`web/server/email-list.ts`, `web/server/resend.ts`. **Invariants.** One mail an inbox a UTC day. Both pages read the list setting at request time and explain the daily limit on a bad link. No answer tells whether an address was known. Only a signed, unexpired token adds one. A purchase never resubscribes anyone. One draft a month. [Unsubscribe and counting limits](../factory/release/README.md#when-someone-wants-to-leave-the-list).

| From | Event | Guard | To |
|---|---|---|---|
| idle | signup | not an address / from another site | refused |
| idle | signup | | sending → sent or failed |
| link opened | Confirm | forged / expired | invalid / expired |
| link opened | Confirm | | on the list |
| daily | paid and opted in, last three days | | on the list, unless unsubscribed |
| monthly | no releases | | nothing |
| monthly | a draft with the month's name exists | | that draft |
| monthly | none | | made; looked for and tried once more after a failure |

### The signup form

`web/app/email-signup-form.tsx`. **Invariant.** A failure is always seen.

| From | Event | Guard | To |
|---|---|---|---|
| typing | submit | not an address / one | error / shown as sent, field emptied |
| pending | it went | | sent |
| pending | it failed | nothing typed since | error, the address back in the field |
| pending | it failed | something typed since | the failed address named, with "Put it back" |
| any | typing | | the last outcome put away |

### Players and lessons

| Machine | States | Invariant |
|---|---|---|
| Showcase (`web/app/showcase-player.tsx`) | idle, loading, playing, paused, failed | one plays at a time. The context sleeps when none does. Play retries a failed load |
| Aligned loop (`web/app/aligned-loop.ts`) | loading, standing in, playing, stopped, error | every track on one clock |
| Lesson player (`web/app/learn/player.tsx`) | idle, loading, playing, error | what returns after an `await` counts only for the current session |
| Blind test (`web/app/learn/blind-corner/studio.tsx`) | practice, trials 1 to 5, done | loading never tells which is X |
| Pole Field lesson (`web/app/learn/pole-field/components/use-pole-field-audio.ts`) | none, starting, ready, active, closed | the newest request alone becomes active, on a context that runs |

### Reading the store and the releases

Success and refusals are kept 60 s, other failures 5 s. Each release page after the first uses the previous page’s last published tag in its cache key, so a new release can push a row across the boundary without hiding it. When GitHub is down, a live page keeps what it had and a build shows "unavailable". Requests go again only where repeating is safe, or after a 429.

## Release tooling

`factory/release` unless named.

### Publish

`factory/release/publish.py`. **Invariants.** Installers leave the draft only after the archive and the store have been read back. Only the two records go public. A release already public is checked, never written.

| From | Event | Guard | To |
|---|---|---|---|
| draft | run | one release, its commit, no other tag | verifying |
| verifying | every file attested | free / paid | publishing / archiving |
| archiving | archived, delivered, read back | rehearsal | stops, the draft as it was |
| archiving | archived, delivered, read back | | installers deleted, publishing |
| publishing | done | | public |
| public | run | this job's own records and commit | verified again, reported as done |
| public | run | anything else, or a rehearsal | refused |

### The store

`factory/release/store.py`. **Invariants.** A file never leaves a list. Two versions of a series stay active, the newer one above. Every write is read back.

| From | Event | Guard | To |
|---|---|---|---|
| none | upload | the same name and digest is there | reused |
| none | upload | | uploaded |
| uploaded | attach | | listed |
| listed | two newer versions arrive | not in this delivery | archived |

### The archive, the bundle and kept payloads

| Machine | States | Invariant |
|---|---|---|
| Archive (`factory/release/archive.py`) | none, release, filled | a name never holds two contents; a half-uploaded file is replaced |
| Release and bundle requests | waiting, running | Each product has its own release queue. Bundles share one. A third start keeps the waiting run, up to [100 waiting per group](https://docs.github.com/en/actions/reference/workflows-and-actions/workflow-syntax#example-queueing-multiple-pending-runs). |
| Nightly bundle check | waiting, due, running | Only a scheduled or nightly run resets its clock. A manual bundle blocks it while queued or running. |
| Bundle (`factory/release/bundle.py`) | idle, planned, built, archived, listed | a private draft build verifies every release record and stops at built. Only published inputs can reach delivery. An archived bundle missing from the store is delivered again under a new version |
| Payloads (`factory/release/payloads.py`) | none, shelved, indexed | the index names only what is there; a half-uploaded one counts as none |

### The watchers

| Machine | States | Invariant |
|---|---|---|
| Store watch (`factory/release/store_watch.py`) | healthy, problem | one issue; the comment goes first, the body records what was told; a 429, a 5xx or no answer is asked again |
| Queue watch (`factory/release/queue_status.py`) | red, failing, stalled, unreadable, waiting for runners, moving | what can't be read is unreadable, never red |

### A build slot

`factory/quality/build_slot.py`. **Invariant.** No more commands run than slots, however one ends.

| From | Event | Guard | To |
|---|---|---|---|
| waiting | a lock is free | | holding |
| waiting | started inside another of its queue | | runs without one |
| holding | the command ends | | free, even if it left a process behind |
| holding | INT, TERM, HUP or QUIT | | the command stopped, then free |
| holding | KILL | | the command holds the lock until it ends |

## Checked and sound

These were tried, and held.

**Notes.** Random keys, pedals, modes, transport and MPE, then everything let go: no hung note in Tract Form, Nitride, Isotidal, HBA-G96, Vitrelith, Kymogram and Torus Glide (3,000 runs each), Kindred (3,600), Varactor (5,600), Subprint and Hatflux (2,000 each) or HBA-2X9 (800). The runs came before the fixes and checked for hangs only, so they missed the notes that die in SM-2, and HBA-2X9's key kept through a new prepare. Torus Glide's MPE Out balanced every note.

**Editors.** Two fingers on one parameter make one gesture. A control hidden, or an editor closed, under a finger ends its gesture once. Lifted and jumped presses commit nothing when cancelled. The save flow and dialogs are safe if their owner goes. Menus check what is under them before they act.

**Hand-offs between threads.** `suspendProcessing` and the VST3 wrapper take the same lock. `HostPrograms` tickets, `StateMailbox`, `TailMemo`, `PlayedMidi`, `StereoDryDelay`, `LatestRender` and Skewline's worker keep their order. Livecut Redux's phrase lease is one compare-and-swap, and a bar read checks its sequence twice.

**Restores.** Kick Stencil, Isotidal, Torus Glide, Tract Form, Varactor and Vitrelith replace everything a session can leave out, so nothing of the one before remains.

**Exports.** A stale WAV can't be published over a newer request. A cancel can't reach the next job. Two processes can't write one file.

**Afterbar.** A second request is refused. A restore mid-request sends the take to be recovered. Cancelling while the key is read sends nothing.

**Website.** A checkout retried leaves only an unused checkout. A mail retried uses one key. Forged and expired tokens are refused. Late answers are ignored by the lessons.

**Releases.** Every writer to the store shares one queue and reads back. A crash between two writes recovers. A bundle of the same day with other bytes is refused. The queue guard never cancels on a failed request.

## What was not checked

- Nothing here was run in a DAW or on an iPad. The hosts were test programs: every product on macOS, Windows and Ubuntu, with every engine under RealtimeSanitizer on Ubuntu and `processBlock` too (Afterbar's apart).
- Nobody has listened to the changes.
- GitHub, Polar and Resend were fakes.
- Afterbar's `Compose.cpp`, `BarPicker.h` and `SoundMap.h` were read in part.
- The iOS apps live in another repository and were not read.

## Keeping this true

- A change to a machine above changes its table in the same pull request.
- A new bad state goes under an issue with how it was reached. When it is fixed, its regression test is named here.
- An invariant that a program can check belongs in a test or in `factory/quality/repo_rules.py`. This file is for the ones that can't be, and for finding the rest.
