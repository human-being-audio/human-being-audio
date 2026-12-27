---
name: hba-touch-editor
description: Make a Human Being Audio editor work under fingers on an iPad, and prove it on the Mac. Covers taps that do nothing or press the wrong thing, menus and dropdowns a finger can't pick from, holds, double-taps and two fingers at once, 44-point targets, the taller deck and shorter stage that touch brings, upright and narrow windows (Split View, Slide Over), and the code only an iPad build compiles (`JUCE_IOS`, the Visage iOS patch, the editor dock, notes played from the editor). Use it whenever the work mentions touch, a finger, an iPad, iOS, an AUv3 or a tap, when getting a product ready for its iPad app, and when changing a kit control, menu, page or top bar that iPad apps also show, even if the request is only about the desktop.
---

# Touch in the studio's editors

An iPad shows the same editor as the desktop. One router, `modules/visage-ui/include/hba/ui/touch_router.h`, decides
what each finger presses, and the off-screen harness runs that same router. So **a touch fault reproduces on the Mac
as a script**, and that script becomes its test. Read the router's header comment first: it states every rule a finger
follows.

`hba-plugin-editor` still governs how an editor looks and behaves. This skill adds what fingers change.

## Work with a finger, not a pointer

1. **See it fail.** Write a script that does what the player's finger did, under `touch on`, at the size their iPad
   shows (sizes in `references/layout.md`). Done when the script fails for the reason reported.
2. **Name the cause** from the table below before editing. A tap that does nothing has at least four causes, and each
   has a different fix.
3. **Fix it where it belongs.** If the kit draws the control, fix the kit: every product has the fault. If the product
   draws it, fix the product, then check for the same drawing in the others.
4. **Prove it** with the list at the end.

| What the player sees | Usual cause | Where to look |
|---|---|---|
| A tab, button or whole row has gone, or does nothing | The stage kept its desktop height, so the deck covers its foot. `touchTargets` calls this `0 points square` | `references/layout.md`, "The stage gets shorter" |
| A small control is hard to hit, or its neighbour answers | It has less than a 44-point square, or two squares overlap | `references/layout.md`, "Rows a finger apart" |
| Something drawn on a picture ignores fingers near it | It is drawn but is no control: the router sees only frames | `references/fingers.md`, "What counts as a control" |
| Tapping a title or an empty edge changes a value | The picture takes presses across its whole frame | `references/fingers.md`, "What counts as a control" |
| A word in a row, or a source such as M1, answers only on a thin strip, or its neighbour answers | The product draws the row itself, or gives the kit's row less width or height than its fingers need | `references/layout.md`, "Rows a finger apart" |
| Dragging a list loads something instead of scrolling | The list chooses on press | `references/fingers.md`, "Holding" |
| A menu closes and nothing is chosen | The option was never pressed in a test | `references/fingers.md`, "Menus" |
| Holding a button or switch does its action and opens the menu | It acts on press | `references/fingers.md`, "Holding" |
| A feature can't be reached at all | It needs Alt, Shift, a wheel, a hover or a right-click | `references/fingers.md`, "What a finger hasn't got" |
| Controls overlap when upright or in Split View | Rows placed at fixed design positions | `references/layout.md`, "Upright" and "Narrow" |
| A tab, a source or the preset's name lights up and shows no page | The deck is away, and the press used `setFocus` | `references/layout.md`, "Upright" |
| It works in every Mac test and fails on the iPad | Code that only an iPad build compiles | `references/ios.md` |

## Getting a product ready for an iPad

Do these in order. Each one changes what the next measures.

1. **Measure.** Script `touchTargets 44` over every page and tab in landscape at 11-inch and mini sizes, and keep the
   counts. They are the before-numbers for the pull request.
2. **Stage height**, then **rows**, then anything the counts still name (`references/layout.md`).
3. **Reach.** Go through the product's own stage and pages for actions a finger has no way to do
   (`references/fingers.md`).
4. **Narrow layout**, if the product is to work in Split View or on a phone. It is a layout of its own, so agree it with the founder
   as a separate piece of work.
5. **Playing.** An instrument needs notes from its own editor: `PlayedMidi` and `MpeSwitch` (`references/ios.md`).

The app itself (its project, signing, playing surface and TestFlight) is kept outside this repository. Pull requests,
commits and comments here say what the editor does under a finger, and leave out the app's code, screenshots and
repository names.

## Proof

- **`touchTargets 44` reports 0** on every page and tab, at each size you claim. Say which sizes you did not claim.
- **Every word that does something was tapped, every list dragged, every switch held**, by script. `touchTargets`
  measures a control's place, never what a press there does (`references/layout.md`, "Measure").
- **A script in the product's `tests/ui/scripts`** holds each fault you fixed, and fails without the fix. Try it.
- **Look at a picture** at each size, with the finger layout on. `touchTargets` measures reach. It does not see a label
  drawn over another, or text cut short.
- **Desktop pictures match main's byte for byte**, at `--display-scale 1` and `2`, unless you meant to change the
  desktop and said so first. Touch layout belongs behind `Context::touch` or `Context::narrow`.
- **`python3 .claude/skills/hba-touch-editor/scripts/ios_syntax.py <product>`** passes if you changed anything
  an iPad build compiles differently. No other check on this repository compiles that code.
- **Every product that includes a changed kit header builds.** HBA-2X9 has its own `Panel` and has broken alone.

A script may run 60 seconds, and the Debug `assertions` build is the slowest to run it. Give each window size its own
script, as Nitride's and Diptych's `touch-targets-*` and `narrow-*` do (`products/nitride/tests/ui/scripts`).

What none of this shows: a real iPad's feel, other apps hosting the plug-in, and sound. Say so in the pull request.
