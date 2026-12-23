# Code only an iPad build compiles

Nothing on this repository builds for iOS: no CI job, no product preset. An error under `#if JUCE_IOS` or
`TARGET_OS_IOS` passes every check and is found when someone next builds an iPad app.

```sh
cd products/<product> && cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM" && cmake --build --preset dev
python3 .claude/skills/hba-touch-editor/scripts/ios_syntax.py <product>
```

The script takes the dev build's own compile commands, points them at the iPhone SDK and at a scratch copy of Visage
with the iOS patch, and checks the syntax of the sources that reach such code, among them the files only an iOS build
has (`IosSurface.mm`, the patch's `windowing_ios.mm`). It takes about 15 seconds. `--all` checks every kit and product
UI source. It links nothing and runs nothing. A new iOS-only file needs its Mac counterpart named in the script.

To find the iOS branches: `git grep -nE "JUCE_IOS|TARGET_OS_IOS" -- modules cmake products`.

Run it after changing any of those files, `editor_dock.h`, `cmake/patches/ios/` or the interface of something they call.
Renaming a method that only an iOS branch calls is the easiest way to break it. Some of those calls sit behind
`if constexpr (requires { … })`, so after a rename the code still compiles, and the feature is gone. `git grep` the old
name before you call a rename done.

## How the editor meets the iPad

- `StudioPluginEditor` (`hba/host/plugin_editor.h`) gives the editor whatever area the app or host offers and shows the
  design whole inside it, or its narrow layout. There is no size menu: a fixed 100% pushed the rest off the screen.
- The preset menu is `kitMenu` (`hba/host/kit_menu.h`), the JUCE menu's options in the kit's.
- Questions and errors are `StudioDialogs` (`hba/host/studio_dialog.h`): on iOS a box in the editor's own view,
  sized for fingers and clear of the keyboard. Never open a window: an Audio Unit extension has nowhere to put one.
- `VisageSurface::cornerInset` reads how far the window's own controls reach. It can change while the bounds stay the
  same, and JUCE then never calls `resized()`. `relayoutAll` exists for that.

## Notes from the editor

An instrument whose own editor plays it needs, in its processor:

- `hba::host::PlayedMidi played;`, drained at the start of `processBlock` into the same handler as its MIDI input.
- `hba::host::MpeSwitch mpe;`, because a playing surface gives each finger a channel of its own. `git grep -l MpeSwitch
  -- 'products/*/plugin/*'` lists the instruments that have one. An instrument without MPE needs that first.

Copy Nitride's `processBlock` and `processBlockBypassed` (`products/nitride/plugin/src/PluginProcessor.cpp`), and its
test ("plays what its editor plays"). Two parts are easy to leave out:

- **`drain` returns false when a message was lost.** One of the lost may be a note-off, so call `allNotesOff`.
- **A bypassed instrument still takes the note-offs.** Without them, a finger lifted during the bypass leaves its note
  sounding when the bypass ends.

`EditorDock` (`hba/host/editor_dock.h`) is where an app puts its playing surface. It is a compile-time hook because every
`PluginProcessor` is `final`. Keep the surface itself out of this repository.

## The Visage patch

Visage has no iOS backend, so `cmake/patches/ios/visage-1.0.0-ios.patch` adds the studio's. The founder normally forbids
patching a dependency. Before you add to it, say so, and offer the fix upstream if it belongs there.

To edit it:

1. Copy a cached Visage that has only the Mac's patches (`~/.cache/CPM/visage/1.0.0-*` with no `visage_windowing/ios`) to
   a scratch folder. Run `git init` there and commit everything.
2. Apply the patch with `patch -p1`, then edit.
3. `git add -A && git diff --cached > <the patch>`.

Do steps 1 to 3 once without editing: the patch must come out byte for byte the same. Reversing the patch on a patched
copy does not give back the original.

Changing the patch changes its cache key, so iPad builds fetch a new copy by themselves. Never edit the cache.
