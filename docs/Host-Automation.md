# Automation in Ableton Live 12

## Play and record

Insert a Human Being Audio VST3 with its Live default installed. For eight mapped Rack knobs, search the browser for the product’s name and open its **.adg**. Both layouts start with the same controls.

| Bank | Controls |
| --- | --- |
| 1 | Macro 1–8. The plug-in shows the sound’s names. The host keeps the numbers across sounds. |
| 2 | Length, Phase, Depth and Speed for each of the first two modulators. A single LFO shares its bank with other real controls. |
| 3 | Sound controls for this device, with Mix and Output where available. |
| 4–8 | More timing, sound and performance controls. |

For any other parameter, unfold the **plug-in device** inside the Rack, enable **Configure**, move the control in the plug-in, then turn Configure off. In Arrangement, press **A** with the computer MIDI keyboard off and choose the lane. Save the Set to keep its layout. Use **Save as Default Configuration** on the plug-in panel if you want that order on new inserts.

Try this on Nitride, Diptych or Kindred. Switch on Mod 1, pick Sync and give it an audible destination. Set Length to one bar. Draw a Phase sweep from 0° to 180°, then step Length to 1/8. Switch to Free to use Rate (Hz). Speed multiplies the clock. Each control keeps its own lane when you change mode. A synchronized clock follows the beat, while a running free clock keeps its position when the rate changes.

Right-click a continuous destination for **Assign to Macro** or **Modulate with**. Use **Edit value** for a precise setting and **Reset to default** to return to the starting value. **Host menu** appears when the host provides commands for that parameter. Live’s Configure workflow is always available for exposed VST3 parameters.

### The wheel and controllers

CC 1 plays the sound’s Wheel routes, including routes that use Wheel as their second source. With no Wheel route it raises Macro 1 from its current value toward maximum. Lowering the wheel restores the underlying value, including any automation still running. A route with its amount at zero still owns the wheel, so moving its depth through zero never switches targets.

Right-click **Macro 1 → Mod Wheel (CC 1)**. Auto follows the sound. Choose **Wheel → Macro 1 only** for a template that always drives Macro 1, **Wheel routes only** for a dedicated Wheel source, or **Off**. Record a wheel performance as MIDI Ctrl 1 in a MIDI clip. Record Macro 1 itself for an absolute device envelope. Avoid also MIDI-mapping the same wheel in Live. For effects, send MIDI from a MIDI track to the plug-in on the receiving track. With lower-zone MPE, send the global wheel on channel 1.

For another knob or fader, right-click the target, choose **Learn MIDI CC**, then move the controller. Right-click again to select Absolute, Pickup or the relative format your encoder sends. Pickup waits for the hardware to reach the current value. MIDI Learn and wheel mode belong to the instance.

### Moving between pads in Timeslip

In the Timeslip VST3 default and Rack, bank 3 puts Slot, Splice Slot, Pad Scan, Splice Center, Splice Time and Splice Gate before Mix and Output. Bank 5 has the four remaining Splice controls followed by Time Depth, Gate Depth, Stereo Slip and Transient Keep. Bank 6 groups Trace Head, Trace Delay and Trace Glide with Hit Lead, Hit Tail, Body Shift, Air Edge and Air Return.

Load **Ghost Cymbals** and open **Traces**. Choose **Trace pads** and drag across the pads to record **Trace Head** while keeping Slot still. The Head menu also offers Live and Tape. Only the filter and drive borrow the reverse move. Record **Trace Delay** to offset the sources in beats and **Trace Glide** to round off the jumps. For a repeating automation shape, hold the view and print a trace to Motion. This replaces the selected Motion curve and resets its clock. Route that Motion source to the destination, then automate its amount. The session saves the curve, never the recorded input.

Put a different pair of shapes on each pad. Record **Slot** for the playing pad and **Splice Slot** for the start of the scan. On **Splice**, choose **Time**, **Gate** or **Scan**. If you use your own layout, enable Configure in Live and drag inside the graph to expose **Splice Center** horizontally and **Splice Time**, **Splice Gate** or **Pad Scan** vertically. **Splice Width**, **Splice Edge**, **Splice Offset** and **Splice Spread** have their own lanes. The shapes themselves travel with the preset or session.

For one trip through the pads, raise **Splice Time** and draw a **Pad Scan** ramp from 0 to 12. The two ends meet. A value of 0.5 reads halfway between the starting pad and the next. For rhythmic modulation without changing the timing, keep both splice amounts at zero and route **Window** to filter cutoff. Record **Splice Center** to move that accent through the bar.

In **Time → Pitch**, drag horizontally for **Pitch** in semitone steps and vertically for **Body Shift**. Set fractional pitches with the Pitch control. **Formant** holds the original resonances at zero Body Shift. Try **Twin Orbit** and record its **Radius** macro to change the size of the movement.

In **Tone → Air Return**, drag across for **Air Edge** and up for **Air Return**. With Configure on, each pair of graph axes exposes separate lanes. The eight Rack mappings stay in place. **Brake** is a modulation source. To record its influence, assign a route amount as described below.

In **Return Fire**, click **Hit** to open **Gate → Tape Hit**. With Configure on, drag the left endpoint for **Hit Lead** and the right endpoint for **Hit Tail**. Turn Configure off, enable Automation Arm and record a pass. Lead can open a filter before a reversed snare because that attack is already on the tape. At the live edge only the tail is available. To automate how much a hit changes the filter, record its matrix amount.

### Recording a matrix amount

Right-click a route’s amount bar in the matrix and choose **Assign to Route Depth 1** or another free slot. With Configure on, move the bar to expose the slot in Live. Each of the eight slots spans −100% to +100%. The assignment remembers the row, source, destination and secondary source. A different route in that row leaves the assignment dormant. Return to the original route to resume it, or clear the slot in **Missing targets**. Removing the assignment restores the sound’s own amount.

### Installing the optional Live files

Merge the supplied **Defaults** and **Presets** folders into the Live User Library. Keep any custom defaults you have made. Use a fresh device to check a new default. Existing instances keep their own layout. These files target Live 12.4.17 and the VST3 editions. Other plug-in formats have their own device identities.

After installing new VST3s, let Live finish scanning before you load a Rack or a Set. If a Set opens during the scan and reports a missing plug-in, wait until the plug-in appears in the browser, then reopen the Set without saving over it.

## Rules for maintaining the controls

The table key determines the parameter ID. The featured flag suggests controller placement. The automatable flag determines whether a host can record the control. Eight Route Depth parameters follow the table on products with a matrix. Afterbar keeps its own Audition parameter and has no macro bank. File selection, sample data, drawn curves, route wiring, preset loading and generation actions are not continuous controls.

Keep the established keys. For the shared lanes, `modNRate` means synchronized **Length**, `modNHz` means **Rate (Hz)** and `modNSpeed` is the multiplier. HBA-2X9 uses `lfoNLength` and `lfoNRate` respectively. The single LFOs use `lfoRate` and `lfoHz`. Cutline uses `motionNLength`.

The following exclusions apply only where explicitly declared in a product’s table. Review new exceptions against the actual operation the control triggers.

| Excluded keys | Reason |
| --- | --- |
| `quality`, `latencyMode`, `oversample`, `mode`, `spectral`, `computeMode` | Engine configuration, GPU/CPU backend switch or latency change. `mode` and `spectral` are Livecut Redux’s processing switches. |
| `glide`, `envSource` | Skewline, Wakefield and Timeslip input settings. Glide sets how quickly the Key source follows incoming notes. Env Source selects the main or sidechain signal feeding the envelope follower. |
| `refPitch` | Concert tuning reference for the whole instrument. |
| `touchPlay`, `padTouch`, `padHold` | Editor audition, held notes or touch interaction. Pad coordinates remain independent automatable axes. |
| `audition`, `auditionLoop`, `auditionScene`, `demo`, `refBassMode` | Audition and reference sources that can add test audio. |
| `monitor`, `monitorTrigger`, `delta` | Monitoring taps for listening to a reference, key or difference signal. |
| `mixLock` | Preset loading preference. Mix itself remains automatable. |
| `midiMode`, `midiMap`, `noteMap`, `keySwitch`, `mpeOut`, `mpeRange` | Input interpretation, outbound note layout, MPE routing or bend range. |
| `voicingPack` | Replaces four chord scenes at once. |
