# Layout for fingers

## The sizes

The design is 1280 across. An iPad shows it at the window's width, so everything in it shrinks except a finger. A phone
shows the narrow column, in the part of the screen its app's playing surface leaves it: under the keys' half when
upright, beside them on its side.

| Where | Window, points | Script line |
|---|---|---|
| iPad Pro 11-inch, landscape | 1194 across | `size 93.3` |
| iPad mini, landscape | 1133 across | `size 88.5` |
| 12.9-inch, upright | 1024 across | `size 80` |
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

`touch on` comes first: without it, a narrow window shows the desktop's design.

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
- **`is not laid out inside the narrow column`**: the page never placed it there.

**A 0 is not proof that everything can be reached.** The count covers what the router calls a control, and takes each as
one whatever it holds. It misses:

- **The parts of a row or list drawn as one control**: the words of a `TokenRow`, matrix rows, the stars in the preset
  list and shape browser, and in a narrow column that browser's banks. The whole measures 44 while a part may answer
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
  desktop width each source is a control narrower than 44 points, and `touchTargets` names it. Only Nitride does this so
  far (`git grep touchWidth -- products`).
- For a row of words of your own, `hba/kit/finger_row.h` works out the cells.
- Where a control must be exactly a square, use `TouchRouter::kSquare` (46). Two neighbours at 44 measure 42 once their
  edges round.
- On a deck page, `rowAfter(height)` places a row under the left column at a finger's distance. `Tape`, `TokenRow` and
  the rest are already spaced by the page.
- Text stops shrinking at `kMinTextPx`, so labels take a larger share of a small window. Measure text with the kit
  (`textWidth`) and leave out what doesn't fit, least important first.
- A width worked out at one scale is wrong after the iPad turns. Work it out in `resized`, or key it on `ctx.scale`.

## Upright

An iPad narrower than 1000 points shows its design only with the deck away. With it, a product that has a narrow column
shows that at the window's full height (`window 699 1110`), and one without shows the whole design at 55 to 78%, where the
deck's last rows lie under the macro bar and can't be pressed. A 13-inch iPad shows the design with its deck at 80%.
**Nitride's own design has controls under 44 points at all of these**, so a product that passes in landscape is not
finished for upright. Check that nothing overlaps there, report the `touchTargets` counts, and don't claim the size
unless they are 0.

An app that puts a playing surface under the editor hides the deck to make room (`EditorBase::showDeck(false)`,
`heightWithoutDeck()`). The script language can't hide the deck, so test that in C++ as
`modules/visage-ui/tests/DeckAwayTests.cpp` does.

## Narrow

Below 700 points (`kNarrowBelow`) a product that has a narrow column shows it: the top bar stays, and the stage, deck and
macro bar stand one under another and scroll. Without one, the whole design shows, too small to play. Nitride has the
only one so far.

To add it:

1. Set `.narrow = true` in the product's `DeckLayout`.
2. Give the stage `narrowHeight(width)`, in design pixels. A `Panel` answers 0 by default, so a stage without one
   vanishes. One function should both add up the height and place the frames: `arrangeNarrow(width, apply)` in Nitride's
   stage.
3. Show on the stage only what belongs to the page that is open. The tabs come first.
4. Go through every page. The kit's own parts (`display`, `valueAt`, `place`, tabs, matrix, library, shape browser)
   arrange themselves. These don't:
   - **`onLayout` is skipped.** Give frames placed there a `narrowRow({&a, &b}, height)`.
   - **A frame that covers the page** needs `cover(...)` in place of `place(...)`.
   - **`onDraw` with fixed positions** draws over the new layout. Read the position from the frame it belongs to.
5. When something changes the page's height, call `ctx.relayout`. When something opens lower down the column, call
   `ctx.reveal(frame)`: in a phone's window the player sees nothing happen otherwise. A deck page opened from outside
   the deck reveals itself once `ctx.revealPage` is set, as `StudioContext` does for the library, the matrix, a source
   and the voicing (`phone-library.txt` in Nitride's scripts).

A finger that lands on no control scrolls the column, and so does one that moves on a dropdown (`hba::ui::TappedOnly`).
A page packed edge to edge with controls that drag can't be scrolled, so leave margins. The reverse catches a `Panel`
that draws its own controls: the router sees none, so **a drag on one scrolls the page instead of moving it**, and
`touchTargets` still reports 0. Lay a hotspot over each part a finger drags: a `BarHotspot` on a bar, whose slow drags
no hold ends and which leaves taps beside it alone, and a `RowHotspot` on a part a held finger opens a menu on. Act on
taps as they lift (`LiftedPress`), since any press may turn into a scroll.
`mapping.cpp` and `matrix.cpp` in `modules/visage-ui/src/kit` do this, and `narrow-responses.txt` and `narrow-matrix.txt`
in Nitride's scripts test it.

A phone's camera, home indicator and system bars never reach the editor: `StudioPluginEditor` places it, its dock and
its About page in the area `ScreenRegions` finds clear, each edge on its own (a folded iPhone Duo is covered on one
side only). Whether that area shows the design or the column is `hba::ui::partShown`'s to say, for want of height as
well as width.

An iPad window's own close and resize buttons sit over the editor's top-left corner. The kit's top bar keeps clear of
them (`Context::cornerInset`). Anything else you put in that corner must too.

`touchTargets` scrolls the column for you. It also fails a control that the column never placed.
