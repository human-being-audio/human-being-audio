# Layout for fingers

## The sizes

The design is 1280 across. An iPad shows it at the window's width, so everything in it shrinks except a finger. A phone
shows the narrow layout, in the part of the screen its app's playing surface leaves it: under the keys' half when
upright, beside them on its side.

| Where | Window, points | Script line |
|---|---|---|
| iPad Pro 11-inch, landscape | 1194 across | `size 93.3` |
| iPad mini, landscape | 1133 across | `size 88.5` |
| 13-inch, landscape | 1366 across | `size 106.7` |
| 13-inch, upright | 1024 across | `size 80` |
| 11-inch, upright, the deck shown | the widest column, 699 | `window 699 1110` |
| iPad mini, upright, the deck shown | the same | `window 699 1029` |
| Half the screen (Split View) | 590 across | `window 590 820` |
| Slide Over | 375 across | `window 375 700` |
| A third of the screen | 320 across | `window 320 700` |
| iPhone, upright, keys under it | 375 to 440 across | `window 402 482` |
| iPhone on its side, keys beside it | 333 to 416 across, about 380 tall | `window 375 381` |
| iPhone on its side, keys away | the widest column, 699 | `window 699 321` |
| iPhone Duo folded, on its side | 330 across, the least there is | `window 330 432` |
| iPhone Duo open, upright | 669 across | `window 669 568` |
| iPhone Duo open, on its side | 951 across, the deck away | `size 74.3` |

An effect has no keys. Its app may dock a bar instead, which takes far less: an iPad mini on its side is then `size 84`,
an iPhone upright `window 402 720`, one on its side `window 591 375` to `window 674 381`, and an open Duo on its side,
too small for the design with its deck, `window 699 575`.

`touch on` comes first: without it, a narrow window shows the desktop's design. A page slides into place as it opens, so
wait 16 ticks after `focus` before measuring.

What fingers change at every size: `Context::touch` is true, the kit's pages put their rows a finger apart, and the deck
grows to make room for them: by 110 design pixels, or more from 78 to 88.5% (`touchDeckGrowth`).

## Measure

```
touch on
size 93.3
tick 10
focus 0
tick 4
touchTargets 44
```

Repeat the last three lines for every page, and for each tab of a page that has tabs (`focus PAGE TAB`). A page number
past the last one shows the last page again. The repo rules refuse that in a product's own scripts, but a scratch script
passes, so take one `shot` per page the first time and check that they differ.

Reading a failure:

- **`gives a finger 0 points square`**: something covers the control, or it lies outside its parent. Making it bigger
  does nothing. Find what is on top.
- **`gives a finger 18 points square`**: its square is cut by a neighbour's, or by the edge of what holds it. Move them
  apart.
- **`is on none of the page's leaves`**: the page never said which group it belongs to, or that only the design has it.

**A 0 is not proof that everything can be reached.** The count covers what the router calls a control, and takes each as
one whatever it holds. It misses:

- **The parts of a row or list drawn as one control**: the words of a `TokenRow`, matrix rows, the stars in the preset
  list and shape browser. The whole measures 44 while a part may answer
  in less. The kit gives its words a finger's height, but a crowded row has no width to spare, and matrix rows stay
  under 44 so that sixteen show.
- **A list that scrolls by wheel only.** A finger can't reach what is below its last row. The kit's own lists drag;
  one a product draws needs `DraggedPress` (`fingers.md`, "Holding").
- **What a press does**: a held switch that flips, or a drag that chooses.

So for every word on screen that does something, tap its middle and 17 points above and below it, and check what opened.
Drag every list and check that it moved and chose nothing. Hold every switch and button that has a menu and check that
the value stayed. When you give the count, name the rows it can't see. `finger-sources.txt`, `finger-presets.txt`,
`finger-responses.txt` and `finger-hold.txt` in Nitride's scripts are the patterns.

## The stage gets shorter

What the deck gains comes off the bottom of the stage. A stage laid out at fixed design positions keeps its
desktop height, so the deck covers whatever stood at its foot. In several products that is the row of page tabs, and
without them the player can't change page. No desktop picture shows it.

Lay the stage out from `height()`. `StagePanel::resized` in `products/nitride/ui/src/stage.cpp` is the model: the cards
share what is lost, and the strips keep their size. At the full height the sums must give the desktop's numbers exactly,
or every desktop picture moves.

Everything drawn by hand has to follow the same sums: a caption, a rule or a hover area still at `px(kSomeY)` is now in
the wrong place. Put the positions in one function that `resized`, `draw` and the hit tests all call.

Then look at every card at its new height, cropped and enlarged. A card that draws at fixed offsets inside itself (rows of
dots, a caption over a bar) runs its own parts together when it is cut, and `touchTargets` can't see that. Fewer rows of
more columns usually reads better than the same rows squeezed. Hold it with `expect contrast.X.Y.W.H VALUE TOLERANCE`,
how far the brightest pixel in a box stands above the darkest: near 0 where the card should be empty
(`finger-cards.txt`).

## Rows a finger apart

- `ctx.touchPx(28)` gives a control's size: the design's own on a desktop, at least 44 points under a finger.
- 44 points stay 44 however small the design is drawn. At 65% they are 68 design pixels. **A row at fixed positions that
  fits at 93% overlaps at 65%.** Lay it out from measured widths, one control after another, and decide what goes when
  there is no room.
- **Give the source strip `touchWidth()`, not `contentWidth()`, when `ctx.touch`**, as far as the stage has room. At its
  desktop width each source is a control narrower than 44 points, and `touchTargets` names it. Where the strip ends at
  the stage's edge, `setTrail` leaves its last word's square the room (`git grep touchWidth -- products` finds those that
  do).
- For a row of words of your own, `hba/kit/finger_row.h` works out the cells.
- Where a control must be exactly a square, use `TouchRouter::kSquare` (46). Two neighbours at 44 measure 42 once their
  edges round.
- On a deck page, `rowAfter(height)` places a row under the left column at a finger's distance. `Tape`, `TokenRow` and
  the rest are already spaced by the page.
- Text stops shrinking at `kMinTextPx`, so labels take a larger share of a small window. Measure text with the kit
  (`textWidth`) and leave out what doesn't fit, least important first.
- A width worked out at one scale is wrong after the iPad turns. Work it out in `resized`, or key it on `ctx.scale`.

## Upright

An iPad narrower than 1000 points shows its design only with the deck away. With it, a product that has a narrow layout
shows that at the window's full height (`window 699 1110`), and one without shows the whole design at 55 to 78%, where the
deck's last rows lie under the macro bar and can't be pressed. A 13-inch iPad shows the design with its deck at 80%.
**Nitride's own design has controls under 44 points at all of these**, so a product that passes in landscape is not
finished for upright. Check that nothing overlaps there, report the `touchTargets` counts, and don't claim the size
unless they are 0. Diptych has 0 at 80% (`upright-13.txt`): its stage moves the row under the top bar down as the scale
falls (`Places::row` in `products/diptych/ui/src/stage.cpp`), and the kit keeps the pictures clear of the macros
(`Context::footPx`).

An app that puts a playing surface under the editor hides the deck to make room (`EditorBase::showDeck(false)`,
`heightWithoutDeck()`). A page is then out of sight, so opening one brings the deck back: the app's surface folds, as
with its own control, and held notes sound on (`EditorDock::showDeck`). That is asked for by which call opens the page:

- **`openStation` or `openMotion` for a press that is only for the page**: a station's tab, a name, a card that opens
  its page.
- **`setFocus` for a press that plays or sets something and brings the page along**: a filter's handle, a routing chip,
  a pad. With `openStation` there, the keys would fold under a player's hand each time they moved the filter.

A repo rule holds every stage's tabs to the first. The rest of a stage is yours to go through when its product gets an
app: `git grep -n "setFocus(" -- products/<product>/ui/src/stage.cpp`. In a script, `deck away` hides the deck and
`expect deck 1` says it came back (`finger-deck-away.txt` in Nitride's).

HBA-3X12's `PluginTests.cpp` measures its stage with the deck away at every iPad's width. Under 1000 points the studio's
top bar and macro bar give a finger only 38 to 42 points. A row of tabs that would have less than a finger each can go:
the pages they open are out of sight with the deck, and the narrow layout that brings them back has tabs of its own.

## Narrow

Below 700 points (`kNarrowBelow`) a product that has a narrow layout shows it (`kit/narrow.h`). Without one, the whole
design shows, too small to play. `git grep -l "narrow = true" -- products` names those that have one: Nitride, whose
stage draws its pages' pictures, Diptych, whose pages each have their own, Pole Field, whose stage draws the Morph
page's and whose other pages have their own, and HBA-3X12, whose stage draws the Clocks page's and whose two filters
share a tab with the Shaper between them.

**Nothing in it slides under a finger.** The founder on the scrolling column it replaced: "they can slide under your
fingers". So a page is still, and as much of it as fits shows at once. The rest is on **leaves**, one tab each. The top bar, the
stations' tabs, the page's picture and the leaves' tabs stay where they are from leaf to leaf. A leaf turns only when its
tab is tapped, or something tapped opens on it: never by a swipe. Lists of names (presets, shapes, a source's routes, a
long menu) scroll, since a finger on a name moves no value. The matrix has depths to drag, so it turns pages of routes.

To add it to a product:

1. Set `.narrow = true` in its `DeckLayout`, and derive its stage from `NarrowStage`: the height of its stations' tabs, its
   picture for the page that is open, and its row of sources. The tabs are `StationTabs` (`kit/station_tabs.h`), placed
   and drawn over the stage's own `Hotspot`s, and the sources' height is `SourceStrip::narrowHeight`: Diptych's stage is
   the plainest example. What a tab says under its name is the product's, in the few words a tab has room for.
2. Name each page's groups with `group("Filter")` before adding what belongs to them. Groups are what leaves are made of,
   so a name is a tab: one short word, and a group a player uses together. Without any, a page is one group.
3. Say what the picture is: `display()` makes its graph that, `picture(frame, name)` any other frame. Where the stage
   already draws the same thing, `wideOnly(display)`.
4. A panel that draws its own controls gives its parts as rows (`drawn`). A card that stands on the stage in the design and
   has no place there in a narrow window comes into a group with `narrowOnly`.
5. A source or a line that opens a page opens the right leaf through `Context::turnTo` (`StudioContext::sourceGroup`).
6. Motion without tabs of its own in the design needs them here, where the sources are on a leaf: `addMotionTabs` on each
   modulator's page and in `makeMatrixPage` (`kit/motion_pages.h`).
7. A browser that takes the stage's place in the design covers the page (`Page::cover`, `makeGalleryCover` in
   `products/diptych/ui/src/gallery.cpp`). It calls `Context::relayout` as it shows and hides.
8. A group's name is a tab, numbered from its second leaf. Keep it off a station's name: a group "Filter" cut in two
   makes a tab "Filter 2" on Filter 1's page.

What went wrong building it, none of it seen by `touchTargets` alone until it was taught to:

- **A page's own size comes first.** Two pages that take the same room change nothing but which one shows, so a page laid
  out before it is sized stays at 0 by 0 and draws nothing.
- **A frame over another hides it.** A deck that covers the whole window eats the stage's picture and sources: it reaches
  only from the first thing of its own to the last.
- **A row of tabs that wraps shows only its first line.** Try the longest names at the least width.
- **Room a phone on its side has is width.** From 600 design pixels across, the picture stands beside the controls.
- **A second finger may be on a tab** while the first drags. The router lets go of a finger whose frame is hidden. A frame
  that draws several parts and shows some of them does it itself, before the part loses its place (`mapping.cpp`), or the
  drag goes on by the design's coordinates and writes wrong values. An arrow that turns routes does nothing while a
  finger is on one. Aim such a script at the control and check that the value moved before the turn.
- **A source on a leaf of its own can't be dragged to a control on another.** Holding the control still offers every
  source, so keep that menu.

Lay a hotspot over each part a finger drags on a panel that draws its own controls, or the router does not know it is
there: a `BarHotspot` on a bar, whose slow drags no hold ends and which leaves taps beside it alone, and a `RowHotspot` on
a part a held finger opens a menu on. `mapping.cpp` and `matrix.cpp` in `modules/visage-ui/src/kit` do this, and
`narrow-responses.txt` and `narrow-matrix.txt` in Nitride's scripts test it.

A phone's camera, home indicator and system bars never reach the editor: `StudioPluginEditor` places it, its dock and
its About page in the area `ScreenRegions` finds clear, each edge on its own (a folded iPhone Duo is covered on one
side only). Whether that area shows the design or the narrow layout is `hba::ui::partShown`'s to say, for want of height as
well as width.

An iPad window's own close and resize buttons sit over the editor's top-left corner. The kit's top bar keeps clear of
them (`Context::cornerInset`). Anything else you put in that corner must too.

`touchTargets` turns the page to every leaf for you. It also fails a frame that is on none, and leaves' tabs that wrap.
