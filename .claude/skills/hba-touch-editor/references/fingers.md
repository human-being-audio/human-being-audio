# Fingers, holds and menus

`hba/ui/touch_router.h` states the rules. This page has what they mean for a control you write, and the faults they
have already caused.

## Script it

`hba/kit/script.h` documents the language. For touch:

```
touch on
size 93.3
tick 10
finger 1 down 180 458
finger 1 up 180 458
tick 10
expect filt2Model 3
```

- Coordinates are design pixels, not points, so they stay the same at any `size`. In the narrow layout they are
  its own design pixels: a finger's point divided by the scale it draws at.
- `tap NAME` and `pull DX DY NAME` put the finger on the middle of the control whose name starts so. Use them wherever a
  control has a name: the script then survives a change of layout. A name that misses lists the ones showing.
- `finger 1 hold X Y` waits for the menu. `finger 2 …` is a second finger, which may land while the first is down.
- `touch on` moves things: the deck starts 110 design pixels higher and rows sit further apart. Coordinates read from a
  desktop picture miss. Take a `shot` with touch on and read them from that, **times 1280 over the picture's width**: at
  `size 93.3` the picture is 1194 wide, and a point read straight off it lands on the control beside.
- Before you call a tap dead, do the same with the mouse (`down X Y`, `up X Y`). If that does nothing either, the
  position is wrong.
- Two quick taps count as a double-tap. Put `tick 30` between taps meant to be separate.

## What counts as a control

To the router, a control is a visible frame that takes keystrokes, or one that takes many fingers. Everything else is
background.

- **Something drawn on a surface** (a tab, a chip, a handle's button) needs a `hba::kit::Hotspot` over it. That gives
  it a finger's square, a place in the Tab order and a name for a screen reader, all at once.
- **A picture that is one control** receives every press inside its frame, its title row included. Tapping "F1 SINE LP
  24" once moved Filter 2 to 20 Hz. Have its `mouseDown` ignore a press outside the plot itself (a `Graph` does with
  `plotOnly`), and script a tap on the title that must change nothing (`titles.txt` in Nitride's scripts,
  `finger-titles.txt` in HBA-3X12's).
- **A picture with several handles** takes a finger for each only if it is a `TakesFingers`. The kit's `Graph` is one.
  Your own canvas must derive from it, or the second finger does nothing. Keep what each finger holds by part, so two
  parts of the canvas move at once (`finger-ribbons.txt` in HBA-3X12's scripts), and check the parts' heights in a
  picture: `touchTargets` measures the canvas, not what is drawn in it.
- **A handle is not measured by `touchTargets`**, which sees the picture as one control. A finger takes hold of a
  `Graph`'s handle from half a 44-point square away, past the plot's edge too. That matters for one only a press on it
  moves (`grabOnly`): script a press 20 points off its ring (`finger-handles.txt` in Pole Field's scripts).

**Where two controls meet**, the router's choice is not the mouse's, so a tap can land on something a click never does:

- Both under the finger: the one inside the other wins, else the one added last. A button laid over a tab loses to a tab
  added after it. Better that they don't overlap.
- A small control on top of a large one (a mute dot on a filter's plate) gets no larger square of its own, because the
  large one is already under every point around it. Make the small one a child of the large one's frame and it does.
  Check that what is left of the large one still gives a finger 44 points.
- A small control in a row just under a surface the player drags takes the surface's edge from it, because a finger
  within 22 points of the control presses it. Derive it from `hba::ui::KeepsToRow`: it then answers above and below
  only in its own square. The source strip's words do.

## Holding

A finger held for half a second opens the control's menu, as a right-click does. The router cancels the press first.

- **Whatever has a menu acts on release**, and only if the release was not cancelled. Otherwise a player who holds
  Mutate for its amounts has already changed the sound. The kit's switches and `TokenRow` do this with fingers, and so
  does `TextButton` once it has `setOnRightClick`. In a control you draw yourself, use `hba::kit::LiftedPress`
  (`controls.h`): `keep` in `mouseDown`, `lift` in `mouseUp`. For a pointer `keep` answers false: act at once.
- **A press that jumps a value to the finger waits too**: a tape's rail, a graph handle that follows the press and a
  `DragPad` with `setAbsoluteX` jump once the finger moves or lifts, so one that rests opens the menu and changes
  nothing. In a control you draw yourself, use `hba::kit::JumpPress` (`controls.h`): `keep` in `mouseDown`, `rests` in
  `mouseDrag`, `lift` in `mouseUp`.
- **A note that sounds while it is held opens no menu**: `TouchAudition` sets `hba::ui::HeldPress::sounds` as its note
  starts, and the router then leaves that finger alone. With Touch Play off the same press opens the stage's menu.
- **A control with nothing to drag** acts on release, and does nothing for a finger that slid off it. The kit's
  dropdowns do (`narrow-dropdowns.txt`). Where a pick does more than set the parameter, give the `Chooser` a `setPick`:
  one whose `onMouseDown` a product replaced opened as the finger landed (`narrow-fingers.txt` in Diptych's scripts). One whose held finger has no menu to open derives from `HasNoMenu`, or a slow
  tap does nothing. A surface that holds several such places compares the place pressed with the place lifted from:
  `LiftedPress` only knows the finger stayed on the surface.
- **Every press can end cancelled**: a system gesture, a call, another app. End the gesture, stop the note and leave the
  action undone.
- **A list a finger can drag chooses as the finger lifts**, and only if it never moved past `TouchRouter::kSlop`. The
  kit's lists do it through `hba::kit::DraggedPress` (`controls.h`): `keep` in `mouseDown`, `drag` in `mouseDrag` for how
  far to scroll, `lift` in `mouseUp` for the press to act on. The preset list (`library.cpp`) is the pattern. A list
  that chooses on press can't be scrolled without choosing.

## Two fingers

- Two controls of one parameter, under two fingers, are one host gesture and one Undo step. The shared models count the
  holders (`hba/host/parameter_gestures.h`). Send gestures through them, not through JUCE's parameter.
- One modulation source is carried at a time. `carryStart` returns false for the second, so check it.

## Menus

- Open every menu through `Context::showMenu` (or `EditorBase::showMenu` from the plug-in). A repo rule holds this.
  JUCE's own popup needs a held finger to open a submenu, and Visage's has rows too small to pick.
- **Test a menu by pressing its rows.** The harness's `choose` runs the option's callback without pressing anything. The
  worst touch fault so far passed every `choose` test: no menu on the iPad could be picked from, because the finger's tap
  went to the window behind and closed it. `finger-menu.txt` in Nitride's scripts is the pattern.
- Mark the current option with `select(true)`, and the submenu that holds it. Then `marked OPTION` can test it.
- Keep to one level of submenu. A second has no room beside it in a narrow window.

## What a finger hasn't got

There is no hover, wheel, Alt, Shift, right-click or keyboard. For each action that uses one, the player needs another
way:

| Desktop | Under a finger |
|---|---|
| Right-click | Hold |
| Alt-drag for a route's depth | The route's row in the control's menu |
| Wheel or arrow keys to step | Drag, or tap the number and type |
| Hover tooltip | Nothing. Anything the player must know has to be on screen |
| A control that shows on hover | Show it always with `Context::touch`, and check it with `contrast` (`finger-stars.txt`) |
| Shift-drag for fine control or a second value | Its own control, or a menu entry |
| Dragging a WAV out | Not checked on an iPad yet. Treat it as missing |

A menu or tooltip that names a key is wrong on an iPad. `Context::touch` decides which text to show.

A text field opens the system keyboard by itself, and the editor moves up to keep the field in view. Use the kit's
field (`hba/kit/field.h`): a text box of your own opens no keyboard.
