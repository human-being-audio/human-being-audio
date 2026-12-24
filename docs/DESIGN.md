# Design principles

**Invent first. Engineer meticulously. Make it worth hearing.** [Rule Zero](PRODUCT.md#rule-zero) applies to the way someone plays an instrument or effect as much as to the sound it makes.

Someone who knows one HBA instrument should know how to operate the next. What they can do with their hands and ears should still surprise them.

## Put the signature gesture on the main screen

Give the player one obvious move that reveals the idea while a note or a loop is playing. Make its effect audible and visible immediately. Let them grab the part of the picture they want to change. In [Tract Form](../products/tract-form/README.md), drag the ribbon horizontally to change throat size and vertically to change focus while a note sounds.

Use the stage for the product’s own picture. Keep the [studio layout and vocabulary](../.claude/skills/hba-plugin-editor/references/design-system.md) around it. In the shared editor, the top bar holds presets, A/B and undo, the deck holds finer adjustments and the macro bar stays within reach.

Use near-black surfaces and one product accent to show selection. Let movement reveal a change in the signal, routing or performance. If the first move needs a paragraph of instructions, revisit the layout. Check the [actual editor](../design/README.md) at its smallest supported size and on a high-density display.

## Make the factory bank teach the instrument

Make Init worth playing. Start the bank with a signature patch someone could recognise tomorrow. Include restrained mix-ready sounds, expressive performance patches, extremes and simple starting points. Remove near-duplicates. Change the notes, velocity or tempo, or try contrasting input material. The [character at the source](PRODUCT.md#hear-the-difference-at-the-source) should survive with optional effects bypassed.

Give every factory sound eight named, patch-specific macros with intentional matrix routes. A **Bite** macro could shorten the attack, brighten the exciter and trim the level so the note gains teeth without jumping out of the mix. [Audition each mapping](../.claude/skills/hba-preset-macros/SKILL.md) on its own sound. Try the macros slowly and quickly, alone and in pairs, including the middle and both ends of their travel.

## Voice the controls

Choose useful end stops and a taper that gives the ear precision where it needs it. Sweep drive, resonance and feedback at several input levels. Listen for unintended gain changes, clicks, steps, lag and dead zones. A slow sweep should sound continuous. A fast move should arrive on time, including under automation.

Use the same mouse and trackpad gestures for fine adjustment, exact value entry, reset and undo across the suite. Make every value a graph handle changes available for typing in the units shown. Resetting an XY pad changes two values in one undo step. Closing the editor mid-drag must [end the gesture in the host](../.claude/skills/hba-plugin-editor/references/host.md#host-gestures).

## Show what moves the sound

Make every musically meaningful continuous control a modulation destination. Give players free and synced LFOs, drawable multi-segment envelopes, retrigger and loop modes, bipolar depths, response curves and a second source to scale a route. Bring macros, performance inputs and useful sidechain sources into the same editable matrix. Explain any exceptions.

Show the base value, modulation range and live result distinctly. A moving cutoff should leave the player’s setting visible. A response graph must agree with the [measured response](ENGINEERING.md#make-the-display-tell-the-truth). Make it clear when a picture predicts the sound or shows only one stage of the signal path.

## Let the player choose the surface

Design for desktop, MIDI hardware and an iPad app together from day one. Sketch AUv3, iPhone and foldable layouts alongside them. Take [Nord Wave 2’s Morph controls](https://www.nordkeyboards.com/products/nord-wave-2/) as a reference. Can you play a second phrase differently with one hand, without opening a menu?

- **Hardware.** Put the eight macros in the first controller bank. Preserve released parameter IDs when changing [controller layouts](Host-Automation.md#rules-for-maintaining-the-controls). Support MIDI Learn, knobs, faders, relative encoders, buttons, pedals, velocity, pressure, pitch, slide and MPE. Allow takeover without a jump.
- **Touch.** Give fingers 44-point targets and room to move together. Map each XY axis independently. Keep playing controls away from the fold. End every gesture and release held notes when a touch is interrupted.
- **Keyboard and assistive technology.** Give essential actions keyboard access, visible focus and screen reader names and values. Leave unused keys to the host so its transport and computer keyboard still work. Provide scalable text, high contrast and reduced motion. Offer a way to complete each action without relying on colour, hover or dragging.

## The playability test

1. Hold a note or loop a beat. Sweep slowly, flick quickly, stop halfway and change controllers. Check that the sound stays put on takeover.
2. Repeat with mouse, trackpad, MIDI hardware, XY and two fingers. Interrupt a touch. Set the same value by keyboard with a screen reader.
3. Record the gesture, undo and redo the edit, then save and reopen the session. Play the automation back. Compare the sound, the display and what the host recorded.
4. Step through the factory bank without touching the fader. Flag surprising level jumps and keep intentional dynamic contrasts.

Run the parts affected by the change. Record what passed, what failed and which hosts, formats, devices and input methods remain untested. Separate scripted checks from hands-on results. Test target hardware before claiming support.
