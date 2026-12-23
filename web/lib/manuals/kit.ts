// What every Human Being Audio editor shares, because each is built on the studio kit
// (modules/visage-ui/include/hba/kit). Each sentence is true of the kit's code for every product; what
// differs between products lives in that product's own manual.
import { isComposer } from "../catalog.ts";
import type { Product, ProductFamily, ProductSlug } from "../catalog.ts";

export interface KitSection {
  id: string;
  title: string;
  body: readonly string[];
}

// Undo depth: modules/core/include/hba/core/history.h's default.
export const HISTORY_DEPTH = 64;

// The controllers each product plays itself, which MIDI learn refuses: the hba::core constants in the
// `learn_` member of the product's PluginProcessor.h.
export const PLAYED_CCS: Record<ProductSlug, readonly number[]> = {
  "hba-3x12": [1, 64, 74],
  isotidal: [1, 64, 74],
  varactor: [1, 64, 74],
  hatflux: [1, 4, 64, 74],
  kindred: [1, 64, 74],
  afterbar: [],
  lumenverb: [1, 74],
  backplane: [1],
  vitrelith: [1, 64, 74],
  "phase-weld": [1],
  resolvent: [1, 64, 74],
  "orbit-tension": [1, 74],
  "peak-mantle": [1, 74],
  cutline: [1, 64],
  "kick-stencil": [1],
  diptych: [1, 74],
  nitride: [1, 64, 74],
  subprint: [1, 64, 74],
  "livecut-redux": [1, 74],
  "pole-field": [1, 74],
  "prism-vein": [1, 64, 74],
  hitglide: [1, 74],
  sendust: [1, 74],
  "strike-body": [1],
  "hba-g96": [1, 64, 74],
  "torus-glide": [1, 64, 74],
  "tract-form": [1, 64, 74],
  "hba-2x9": [1, 64, 74],
  kymogram: [1, 64, 74],
};

// The products whose parameter table marks what Mutate may vary, so the top bar shows it.
export const MUTATES: readonly ProductSlug[] = [
  "lumenverb",
  "backplane",
  "hba-3x12",
  "isotidal",
  "varactor",
  "hatflux",
  "vitrelith",
  "phase-weld",
  "resolvent",
  "orbit-tension",
  "peak-mantle",
  "cutline",
  "kick-stencil",
  "diptych",
  "nitride",
  "subprint",
  "livecut-redux",
  "pole-field",
  "prism-vein",
  "hitglide",
  "sendust",
  "strike-body",
  "hba-g96",
  "torus-glide",
  "tract-form",
  "hba-2x9",
  "kymogram",
];

// Mutate's amounts, the one it starts at, its level limits and its tries per press: hba/core/mutate.h.
export const MUTATE = {
  amounts: [10, 25, 50, 75, 100],
  fallDb: 9,
  riseDb: 3,
  start: 50,
  tries: 4,
} as const;

const CC_ROLE: Record<number, string> = {
  1: "CC 1, the mod wheel",
  4: "CC 4, the hi-hat pedal",
  64: "CC 64, the sustain pedal",
  74: "CC 74, MPE slide",
};

const listed = (items: readonly string[]): string =>
  items.length < 2
    ? items.join("")
    : `${items.slice(0, -1).join(", ")} and ${items.at(-1)}`;

const playedText = (name: string, ccs: readonly number[]): string =>
  ccs.length === 0
    ? ""
    : ` ${name} plays ${listed(ccs.map((cc) => CC_ROLE[cc] ?? `CC ${cc}`))} itself, so ${ccs.length === 1 ? "it is" : "they are"} not learned either.`;

// What a drum does once a variation is made: its PluginModel::finishMutation and mutated().
const MUTATE_AFTER: Partial<Record<ProductSlug, string>> = {
  "kick-stencil": " Kick Stencil then plays the kick so you hear it.",
  "strike-body":
    " Strike Body then lines the shell and wire up with the body again, as Auto-Align does, adds (Mut) to the preset’s name and strikes the hit so you hear it.",
};

const mutateText = (name: string, slug: ProductSlug): string =>
  `Mutate varies the sound you have. Each press moves the controls ${name} marks for it, further at a higher amount, and leaves the rest as they are, the macros, the output and Quality among them.${MUTATE_AFTER[slug] ?? ""} The amount sits beside Mutate: click it to step through ${listed(MUTATE.amounts.map((a) => `${a}%`))}, or right-click either one for the list. A new instance starts at ${MUTATE.start}%, and the amount is saved with your session; presets, Undo and A/B leave it alone. Before you hear a variation, ${name} plays it offline and pulls it back toward the sound you had until it is no more than ${MUTATE.riseDb} dB louder, in peak or loudness, and no more than ${MUTATE.fallDb} dB quieter. If none of ${MUTATE.tries} tries fits, the press changes nothing. Each press is one undo step, in the slot you are on.`;

const MOD = "⌘ (Ctrl on Windows and Linux)";

// The on-render step a product with a Quality offers (hba/host/render_quality.h), as every such product's manual
// says it where it describes its Quality.
export const MPE_PLAY =
  "Enable MPE in the host and switch it on in the instrument. Use the lower zone. Channel 1 controls the whole instrument and channels 2–16 carry individual notes, with a default bend range of ±48 semitones per note. Hold a fifth and bend just the upper note to check the connection. Pressure and slide (CC 74) shape each finger. If the controller sends release velocity, lift quickly to shorten that note’s tail. The MPE switch stays with the session when you change sounds.";

export const ON_RENDER =
  "ON RENDER sets the step a bounce or export plays at when your host renders offline: As live, or a step above the one you play at. Your session keeps it, presets and A/B leave it as it is, and a host that renders in real time plays the live step.";

// Microtuning on the polyphonic synths (hba/host/tuning.h): ODDSound MTS-ESP, MTS SysEx, Scala .scl/.kbm, and A4.
export const MICROTUNING =
  "A4 sets concert reference pitch from 415 to 466 Hz (440.0 Hz by default), scaling 12-TET, MTS-ESP and Scala tunings alike. TUNING follows a connected MTS-ESP master live (including notes already held) or incoming MIDI Tuning Standard SysEx, and opens a menu to load local Scala .scl scale and .kbm keyboard mapping files. A local Scala file overrides MTS-ESP until you choose Reset; your session embeds loaded .scl/.kbm files and A4 pitch, while presets, Undo and A/B leave tuning as it is.";

export const kitSections = (
  product: Pick<Product, "name" | "slug">
): KitSection[] => {
  const { name, slug } = product;
  if (isComposer(slug)) {
    return [];
  }
  const mutates = MUTATES.includes(slug);
  return [
    {
      body: [
        `The top bar holds ${name}’s wordmark (click it for About), the preset’s name between ‹ and › arrows, CPU, ${mutates ? "Mutate and its amount, " : ""}A and B, Undo, Redo and the meter. CPU is the time ${name} takes to process each block of audio as a share of the block’s length, smoothed over about a third of a second of audio and read twice a second. The arrows step through the presets and wrap around at either end. Click the preset’s name to open the library and again to close it. Right-click the name for the preset menu, which has one submenu per category, ${name}’s own preset actions if it has any, ${mutates ? "Mutate, " : ""}Save User Preset…, and a copy between A and B.`,
        ...(mutates ? [mutateText(name, slug)] : []),
        "The library lays the presets out in four columns. Its tabs are All, Favourites and each category, each with its count. Type in Search presets to narrow the list: every word you type must appear in a preset’s name or category, in any case, and Escape clears the field. Click a preset to load it, and click its star to keep it in Favourites. The arrow keys load as they move: Left and Right go one preset, and Up and Down one row. Where a preset carries a fingerprint, it is a strip of 24 band levels from 40 Hz to 20 kHz, measured from the plug-in’s own engine, so you can see a preset’s balance before you hear it.",
        `Factory presets are sorted by category, then by name. Presets you save are .json files in Music/Human Being Audio/${name}/${slug === "kindred" ? "Kits" : "Presets"}: ~/Music on macOS and Linux, and your Music folder on Windows. They are listed after the factory presets: those at the top of the folder under User, and those in a folder inside it as a category named for that folder (folders inside it count toward it). The library reads the folder again each time it opens, so a preset you delete there is gone the next time you open it. Favourites are kept beside it in Library/Favourites.json, so every copy of ${name} shares them.`,
        `Along the library’s foot are Import…, Export…, Rename…, Move to Trash… (Move to Recycle Bin… on Windows) and Show Folder, and right-clicking a preset offers the same. They act on your own presets: a factory preset loads, but it is not renamed, exported or moved to the trash. With one of yours picked, F2 renames it and Delete moves it to the trash after asking. Renaming or importing never overwrites a preset without asking: when the name is taken you choose to replace that preset, which goes to the trash, or to pick another name. A renamed preset keeps its star. Import takes one or more preset files and saves each in the folder under its own name; a file from a newer version of ${name}, or one that is not a ${name} preset, is refused with the reason. Show Folder opens the folder in Finder, Explorer or your file manager.`,
        `Your host’s program list (a VST3 host’s Program menu, or an Audio Unit’s factory presets) is ${name}’s factory presets, in a fixed order that new presets join at the end. Picking one loads it as the library does; with the editor open it is one step of Undo. The host shows the factory preset last loaded from either place: loading one of your own presets, or changing a control, leaves it as it was. A session reopens on the program it was saved on, and picking that program again changes nothing, so your edits are never undone that way. To go back to a preset as it shipped, load it in the library.`,
      ],
      id: "presets",
      title: "Presets and the library",
    },
    {
      body: [
        `${name} has eight macros, in the bar along the bottom of the window. A macro is a host parameter whose only job is to move what it is routed to, so one automation lane can move several controls at once. Each cell shows a numbered disc, a label, its value from 0 to 100, a bar, and a tick for each control it moves. The label is the name you gave the macro, or else the name of what it moves (with +N when it moves more than one thing), or else MACRO n.`,
        "Drag a cell up or down to set the macro; hold Shift for fine moves, and double-click to reset it. Drag the numbered disc onto a control to route the macro there. Click the disc without dragging to make that macro the source Alt-drag sets depth for (see below). Double-click the name to rename the macro, in up to 24 characters. A rename can be undone, and names are saved with your session.",
        "Hover a macro to light the controls it moves, or hover a control to light the discs of the macros that move it. Right-click a macro for its menu. It has one submenu per target, with depths from −100% to +100%, Response…, Invert and Remove; then Edit responses…, Rename, Set to zero (back to the macro’s default) and Show the matrix.",
      ],
      id: "macros",
      title: "Macros",
    },
    {
      body: [
        "A route connects a source to a control by an amount from −100% to +100%. How far a full-depth route reaches depends on the control. Controls on a logarithmic scale, such as frequencies, move in octaves (two at full depth, unless the product sets its own reach). Angles wrap around, and everything else moves in a straight line.",
        "Right-click a modulation target and choose Assign to Macro or Modulate with. Or drag a chip from the source strip onto a control: the control under the pointer shows that it can take the route, and releasing over a choice or empty space does nothing. Or Alt-drag (Option-drag on macOS) a control to set how far the selected source moves it. Click a source’s chip (the selected chip is underlined) or a macro’s disc to select it. Alt-drag creates the route if it does not exist; drag right or up for more and left or down for less, and release at zero to remove the route. A route made from a menu or by dragging a chip starts at +35%.",
        "Every control shows what moves it. The tags of its sources are listed beside it (+N when there are more), the rail under it shows where its value sits and how far each source can reach, and a live span shows where modulation has it right now. Right-click a control to change a route’s depth, invert it, remove it, open its response, reset the control to its default or show the matrix. A choice is not a modulation target.",
        "The matrix page shows sixteen routes at a time; its caption says whether the plug-in holds sixteen, thirty-two or forty-eight, and when it holds more than sixteen a switch flips between pages of sixteen (1–16, 17–32, 33–48). Click a route’s source or destination to choose from a list; right-click or Shift-click steps back one. Drag the amount bar left or right (Shift for fine moves), and double-click it for 0. A live dot shows when a route is sounding, and its glyph opens the route’s response. Routes are saved with your session, and every edit is one undo step.",
        "To automate the amount of a route, right-click its amount bar in the matrix and choose Assign to Route Depth 1 or another free slot. Move the bar to record that slot. The eight assignments stay with this instance. If a different sound uses the row for another source, destination or via, the lane waits until its original route returns. Remove the assignment to hear the sound’s own amount again.",
        "A response bends a route’s source before its amount is applied, and each destination of a source has its own curve. On the Responses page, choose a Source, then one of its destinations, or add one. Click to add a point, drag a point to move it, double-click it to remove it, and drag a line to bend it. Points snap to sixteenths across and eighths up; hold Shift to place them freely. Right-click a point for Line, Smooth, Hold or Delete point, or empty space for Straight response, Copy response, Paste response, Invert depth and Remove route. Shapes offers starting curves: Straight, Ease in, Ease out, S-curve, Late, Early, Peak, Steps and Invert.",
        "Each Motion modulator has its own page. The modes a plug-in offers are among these. Sync follows the host’s position. Retrig restarts on each note. Envelope plays once from the note, holds at its sustain point while the note is held, and plays on to the end when it is released. Free runs in Hz on its own clock, and Free R runs in Hz but restarts on each note. Lengths are set in bars and note values. Where a modulator has them, Feel makes the length dotted (×1.5) or triplet (×2/3), and Speed reads the cycle faster or slower in musical steps from ÷4 to ×4. Swing delays every second sixteenth, in Sync and Retrig only: 50% is straight, two-thirds a triplet shuffle, and 75% the most. Follow locks a modulator to another at a ratio.",
        `Draw a shape in the curve editor, on the modulator’s own grid of bars, beats and sixteenths. POINT adds, moves and removes points; DRAW is a pencil; LINE draws a straight line; Shift draws off the grid. GRID sets the grid, which starts at 1/16. INVERT, REVERSE, MIRROR, ×2 (repeat), ‹ › (nudge a step) and RANDOM change the whole shape. Editing a built-in wave turns it into a drawn curve. The SHAPE strip steps through a bank with ‹ ›, stars a shape, saves yours and opens the browser. Its factory banks are Basics, Pumps, Gates, Rhythms, Wobbles, Risers, Bounces, Stutters, Euclidean and Random. Your own shapes and starred ones are in Yours and Favourites, kept in Music/Human Being Audio/${name}/Curves/Shapes.json.`,
      ],
      id: "modulation",
      title: "Modulation matrix and Motion",
    },
    {
      body: [
        `Undo and Redo are in the top bar, lit when there is something to undo or redo. ${MOD}Z undoes; ${MOD}⇧Z or ${MOD}Y redoes. ${name} keeps ${HISTORY_DEPTH} steps. A burst of wheel notches or arrow keys on one control is one step, which ends after 450 ms of quiet. A drag, a click or a menu pick is always a step of its own, and a click that moved nothing leaves none. History belongs to the plug-in rather than the window, so it survives closing and reopening the editor.`,
        "A and B hold two complete settings to compare. Click A or B to switch. The first switch to B starts it as a copy of A. Each slot keeps its own history, so Undo after a switch walks back only through the edits made in that slot. Right-click A or B to copy the slot you are on to the other; the copy is a step in the other slot’s history, so you can undo it there.",
      ],
      id: "history",
      title: "Undo, redo and A/B",
    },
    {
      body: [
        "Drag a value sideways and it follows the pointer; drag up or down and about 190 pixels cover its range. Values land on the ticks of their scale; hold Shift to move freely between them at a tenth of the speed. Click or drag the rail under a value to jump to that point, and flick it to let it coast to a tick. The mouse wheel moves one tick per notch. Double-click to return to the default.",
        "Click the number without dragging to type a value: Return commits it, Escape cancels, and clicking away commits. A bare number is read in the unit shown, so 20 is 20% on a percentage and 350 is 350 ms on a time. Units can be typed as you would write them: 2.4k or 2.4 kHz, 0.35 s, -3db, st or semis, ct or cents, 45deg, x2.5. Where a frequency shows its note, typing a note alone (G3, F#2, Bb1) sets that pitch, with A4 at 440 Hz. Text that can’t be read leaves the value as it was, and a value that is not zero never reads as zero. A control with named steps opens its list instead.",
        `Tab and Shift-Tab move keyboard focus through the controls, and the focus outline shows only while you use the keyboard. With a value focused, the arrows step one tick and Shift-arrows 0.1% of the range, and Return opens typing. Buttons press with Return or Space. On either, Shift-Return does what a right-click does, so a value’s menu, Learn MIDI CC among it, is a key away. Keys ${name} doesn’t use, and arrows held with ${MOD}, go to your host, so after a click Return and Space still reach its transport.`,
      ],
      id: "values",
      title: "Typed values and the keyboard",
    },
    {
      body: [
        "In Ableton Live 12, insert the VST3 with its Human Being Audio default installed or load its Rack. The first bank holds Macro 1–8. The next starts with Length and Phase. For another control, unfold the device, enable Configure, move the control in the plug-in, then turn Configure off. Right-click Live’s panel to save your own default configuration. Where your host supplies extra commands, right-click a control and choose Host menu.",
        "The mod wheel (CC 1) plays the sound’s Wheel routes. When there are none, it raises Macro 1 from its current value toward maximum. Lower the wheel to return to the recorded value. Right-click Macro 1 and open Mod Wheel (CC 1) to choose Auto, Wheel routes only, Wheel → Macro 1 only or Off. For an effect, route MIDI to the plug-in first.",
        "Right-click a control or macro, pick Learn MIDI CC, and move a knob, fader or pedal on your MIDI controller. The control takes that controller without moving, and from then on the controller moves it on any MIDI channel: the control follows, the sound takes each move as it takes automation, and your host is told the new value. Across the controller’s travel from 0 to 127 a value covers its whole range, a control with named steps goes through them in order, and a switch turns on at 64. A setting your host does not automate can’t be learned, and its menu says so instead. A learned control’s menu names its controller, as Forget MIDI CC 20, and sliders with room for it, switches and macros also show it in small type.",
        "After learning, right-click again to choose a MIDI CC mode. Absolute follows the knob position. Pickup waits until the knob reaches the current value. For an endless encoder, choose the matching relative format (two’s complement, binary offset or signed bit).",
        "While a control waits for a controller it is outlined and shows MIDI. Press Escape or click anywhere to stop waiting, and only one control waits at a time. Each controller moves one control and each control answers to one controller, so learning a controller that already moves something takes it from there, and the editor says from what. To let a controller go, right-click its control and pick Forget MIDI CC.",
        `Some controllers are never learned, and the editor says why when you move one: bank select (CC 0 and 32), data entry (CC 6 and 38), the RPN and NRPN numbers (CC 96 to 101) and the channel-mode messages (CC 120 to 127).${playedText(name, PLAYED_CCS[slug])}`,
        `What you learn is saved with your session and belongs to this one instance of ${name}: ${name}’s own presets, switching between A and B, and Undo leave learned controllers alone, while a preset saved by your host carries the controllers it was saved with. In the standalone app, turn your controller on first: click Options, choose Audio/MIDI Settings…, and tick it under Active MIDI inputs.`,
      ],
      id: "midi",
      title: "Automation, mod wheel and MIDI learn",
    },
  ];
};

const ROUTING: Record<ProductFamily, (name: string) => string> = {
  effect: (name) =>
    `Insert ${name} on an audio track or bus in your host and play audio through it.`,
  instrument: (name) =>
    `Insert ${name} on an instrument track in your host and play it from a MIDI keyboard or clip.`,
  midi: (name) =>
    `${name} sends MIDI. Insert it where your host runs MIDI plug-ins and route its output to an instrument; it also has a sound of its own, so you hear it before you route it.`,
};

export const quickStartFor = (
  product: Pick<Product, "family" | "name">
): string[] => {
  const { name, family } = product;
  return [
    ROUTING[family](name),
    "Click the preset name at the top to open the library. Search it, star your favourites, and step through presets with the ‹ › arrows.",
    "Move the eight macros along the bottom to hear the preset’s main moves.",
    "Every value can be dragged, typed after a click, or double-clicked back to its default. The parameter reference below lists each page’s values with their ranges.",
    "Right-click any control to modulate it, or drag a source from the source strip onto it.",
    `Click B to try a change against A, and ${MOD}Z to undo.`,
  ];
};
