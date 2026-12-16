#!/usr/bin/env python3
"""Performance routes for Crossdrive. Each score leaves its preset's performance at zero intact."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "factory"))
from macros_lib import line_routes, main, names_of, own_routes, rest, set_macros  # noqa: E402  # standalone CLI bootstrap

PRESETS = Path(__file__).resolve().parent.parent / "presets"
SCORES = {
    "piston": [
        "Burr: lowWet .43, point16 -.61, point1 .66", "Torque: lowFeed .54, midFeed .45, outputGain -.19",
        "Shift: mod1Speed .92, mod2Speed .92", "Slack: motion -.95, midOut -.55",
        "Rings: lowMid .63, highFeed .42, outputGain -.18", "Slide: lowSplit -.22, point12 -.58",
        "Stall: drive .42", "Spray: spread .67, highOut .55, outputGain -.26, point5 .59",
    ],
    "off-grid": [
        "Hiss: highFeed .74, highWet .31", "Ripple: lowMid .74, midWet .41",
        "Pocket: mod1Swing .67, mod2Swing .67, highSplit -.25, highOut -.55", "Stutter: mod2Speed .97, mod1Speed .92",
        "Break: lowWet .54, bias -.89", "Shut: motion -.96, highOut -.77",
        "Body: lowOut .51, lowSplit .17, outputGain -.34", "Bleed: spread .72, lowHigh .51, midOut -.62",
    ],
    "night-bus": [
        "Glare: highFeed .49, highOut .31, outputGain -.16", "Snag: lowMid .61, midHigh .49, midFeed .26, midOut -.67",
        "Looper: mod1Speed -.96, mod2Speed -.96", "Jolt: mod2Phase .54, mod1Phase -.32, midWet .37",
        "Dim: motion -.97, highOut -.59", "Seats: lowSplit .25, lowOut .44, outputGain -.24",
        "Brakes: midOut -.73", "Neon: spread .68, highOut .64, outputGain -.28",
    ],
    "hold-music": [
        "Tint: midFeed .67, highFeed .49, outputGain -.16", "Twine: lowMid .67, trio .64, midOut -.48",
        "Hurry: mod1Speed .97, mod2Speed .97", "Muffle: highSplit -.32, highOut -.79",
        "Flutter: mod1Phase .59, mod2Phase -.31", "Hold: motion -.96, mix -.35",
        "Velvet: lowSplit .16, lowOut .48, outputGain -.32", "Glitter: spread .63, highOut .62, outputGain -.32",
    ],
    "sawtooth": [
        "Sizzle: highFeed .65", "Square: fold .53",
        "Drop: mod1Speed -.94, mod2Speed -.95", "Flam: mod2Phase .82, highSplit -.19",
        "Heel: lowMid .59, midOut -.54", "Freeze: motion -.93, midFeed -.44",
        "Vise: drive .51", "Fray: spread .68, bias -.92, highOut -.56",
    ],
    "inkjet": [
        "Spatter: point6 .96, point14 -.92, midFeed .43", "Smudge: motion -.93, highOut -.47",
        "Align: mod1Phase -.88, mod2Phase .51", "Spool: mod1Speed .89, mod2Speed .92",
        "Clog: midOut -.89", "Fill: lowMid .55, outputGain -.27",
        "Ink: lowWet .67, lowFeed .68", "Mist: spread .66, highOut .56, outputGain -.24",
    ],
    "octave-ink": [
        "Octave: lowWet .57, lowFeed .44, outputGain -.11", "Copper: bias -.96, lowMid .51",
        "Root: lowWet -.33, lowOut .32, outputGain -.33", "Cusp: lowSplit -.29, midFeed .75, lowFeed -.45",
        "Veil: highWet .49, midWet .47, highOut -.41, lowWet -.18", "Fuzz: drive .48, fold .58, lowWet .28",
        "Scoop: midOut -.83, fold .62, bias .54", "Air: spread .87, highOut .63, outputGain -.34, lowFeed .53",
    ],
    "ripsaw": [
        "Teeth: lowFeed .53, point4 -.9, lowWet .39", "Kink: point13 .89, point16 -.87, point6 .85, point9 -.56",
        "Vise: drive .43", "Tongue: lowSplit -.28, midFeed .37",
        "Pin: lowMid .66, point10 -.66", "Shave: lowWet -.52, midWet -.65, highWet -.56",
        "Down: point1 -.3, lowOut .46, outputGain -.34", "Sparks: spread .86, highFeed .74, highOut .31, outputGain -.21, point14 -.73",
    ],
    "freight": [
        "Scrape: midFeed .51", "Dust: highFeed .54, highWet .29, highOut .32",
        "Gulf: lowSplit .22, midOut -.42", "Axle: midHigh -.52, highOut -.82",
        "Chase: mod1Speed .95, motion .73, highSplit -.29, highOut -.42", "Brake: midFeed -.64, midWet -.51",
        "Rails: lowMid .66, lowFeed .73, lowOut .4, outputGain -.23", "Wash: spread -.94, mix -.68",
    ],
    "cross-talk": [
        "Solder: highFeed .45, midHigh .71, midFeed .52", "Duct: lowMid .65, lowFeed .47",
        "Alloy: trio .84, lowSplit -.24, highSplit -.26", "Flux: fold .65, bias .58, highOut -.63, lowWet .47",
        "Brass: lowWet .81, midWet .44", "Bell: midOut -.88",
        "Snap: lowOut -.62, highOut .37, outputGain -.09", "Sides: spread .77, highOut .54, outputGain -.31",
    ],
    "two-step": [
        "Fizz: highFeed .74, highOut .36, outputGain -.21", "Ghost: midFeed .57, envRelease -.96",
        "Grip: lowMid .77, midHigh .47, highFeed -.58", "Fray: drive .52, midWet .19",
        "Flam: envAttack .98, midOut -.57", "Duff: lowWet .61, fold .55, midOut -.45",
        "Kick: lowOut .54, lowSplit .12, outputGain -.38", "Shell: spread .83, highOut -.69, highSplit -.17",
    ],
    "newsprint": [
        "Bark: midFeed .58, outputGain -.17", "Torn: point9 -.42, point12 -.64, point8 .35",
        "Crack: envAttack .95, highFeed .68, outputGain -.19", "Flake: point3 .83, point14 -.97, drive .48, lowWet .52",
        "Stack: lowMid .74, drive .42", "Dust: midOut -.74, highSplit -.18",
        "Punch: lowOut .52, lowFeed .35, outputGain -.32", "Fold: spread .77, midHigh -.38, highOut -.82",
    ],
    "crash-cart": [
        "Tear: drive .42, mix .21", "Fuse: lowMid .68, midHigh .49, midFeed .44",
        "Glass: highFeed .58, highOut .67, outputGain -.24", "Ash: fold .33",
        "Round: lowSplit .27, lowWet -.36, outputGain -.08", "Panic: bias -.89, midOut -.63",
        "Recover: mix -.59, outputGain -.22", "Collide: spread .69, trio .62, highOut -.62",
    ],
    "pollen": [
        "Amber: midFeed .53, highFeed .31, outputGain -.17", "Honey: point8 .27, point9 -.36, point10 -.34",
        "Haze: midWet -.64, lowWet .59, lowFeed .49, outputGain -.2", "Shake: mod1Speed .97, motion .64, highFeed .61",
        "Swarm: drive .56, midHigh .51", "Breeze: highSplit -.27, highOut -.71",
        "Flute: midOut -.84, lowSplit .12", "Float: highOut .55, spread .58, outputGain -.34",
    ],
    "velour": [
        "Prism: highFeed .86, highWet .42", "Suede: midOut -.76, midFeed -.47",
        "Rake: midFeed .67, lowMid .58, mix .17", "Hush: highOut -.96, highSplit -.22",
        "Punch: lowFeed .64, lowWet .58, outputGain -.23", "Scorch: drive .47, midWet .35",
        "Silk: fold .55, bias -.87, mix .16, midOut -.58", "Glow: spread .73, highOut .57, outputGain -.29",
    ],
    "undertone": [
        "Shine: highFeed .69, mix .18, outputGain -.24", "Brown: midFeed .56, lowMid .53",
        "Body: lowWet .47, lowFeed .53, outputGain -.27", "Velvet: edge .72, bias -.79, drive .59, highOut -.62",
        "Grit: fold .41, midFeed .46, mix .23", "Smile: midOut -.71, highOut .23",
        "Dark: highSplit -.25, highOut -.86", "Loft: spread .87, highOut .54, outputGain -.32",
    ],
    "bakelite": [
        "Gold: midFeed .52, highFeed .38, outputGain -.16", "Wool: highSplit -.23, highOut -.72",
        "Spool: drive .49, lowMid .45", "Hiss: point9 .22, point8 -.19, outputGain -.22",
        "Groove: point10 -.39, point9 -.23, point8 .29", "Dip: midOut -.77",
        "Box: lowSplit .19, lowFeed .51, outputGain -.26", "Panorama: spread .74, highOut .54, outputGain -.27",
    ],
    "undercurrent": [
        "Shimmer: highFeed .64", "Throw: mod1Speed .97, mod2Speed -.92, highFeed .49",
        "Tide: motion -.91, midFeed -.65", "Wake: lowFeed .57, lowWet .42, outputGain -.22",
        "Depth: midHigh .45, lowMid .66, fold .32", "Lilt: highSplit -.26, highOut -.59",
        "Hollow: midOut -.73", "Foam: spread -.88, highOut .61, outputGain -.24",
    ],
    "sine-bloom": [
        "Brass: lowWet .55, highFeed .77, edge .6", "Rasp: fold .55, lowMid .38",
        "Velour: bias -.91, midWet -.59, midOut -.66", "Round: lowFeed -.9, highOut -.79, lowWet -.33",
        "Crest: lowSplit -.23, midFeed .49", "Pulse: motion .66, mod1Speed .94, lowHigh .72",
        "Shadow: lowWet .45, highSplit -.26, highFeed -.43", "Air: spread .86, highOut .52, bias .78, outputGain -.31",
    ],
    "underwire": [
        "Flame: highFeed .65, midFeed .48", "Velvet: edge -.56, midWet -.46, highWet -.57",
        "Sting: bias -.91, midHigh .56, highFeed .42", "Tilt: highSplit -.32, highOut -.62",
        "Tooth: fold .54", "Flood: lowSplit .32, midFeed -.54",
        "Shiver: mod1Speed .9, motion .63, highOut -.71, midHigh -.37", "Halo: spread .76, midHigh .51, highOut .45, outputGain -.14",
    ],
    "upper-cut": [
        "Scald: highWet .41, midWet .35, highFeed .6", "Knot: lowMid .53, trio .64",
        "Punch: edge .76, drive .76, midFeed .51, lowMid .59", "Hush: highOut -.85, midOut -.83",
        "Bubble: fold .8, lowHigh .59, mod1Speed .86, outputGain -.21", "Half: bias .75, lowSplit -.31, lowWet .37",
        "Hammer: lowWet .61, lowFeed .57, outputGain -.16", "Wing: spread .74, highSplit -.36, highOut .45",
    ],
    "velvet-grip": [
        "Glint: highOut .6, highFeed .58, outputGain -.23", "Felt: point16 -.84, point1 .89, point3 .79, point13 -.76",
        "Cherry: point5 .55, point12 .38, midFeed .42", "Sleep: lowWet -.34, midWet -.71, highWet -.84",
        "Carve: lowSplit .3, midOut -.78", "Honey: drive .57, lowMid .51",
        "Bell: point10 -.6, point7 .47, highSplit -.25", "Room: spread .69, highOut -.79, lowHigh .76, highFeed -.49",
    ],
    "switchyard": [
        "Clang: highFeed .6, midFeed .42", "Stride: mod1Speed .94, mod2Speed .94",
        "Lean: mod1Swing .88, mod2Swing .88, highSplit -.16", "Fill: midWet -.67, midHigh .37",
        "Brakes: motion -.91, highOut -.52", "Toll: point6 .78, point11 -.86, point16 -.44",
        "Thump: lowOut .5, lowSplit .15, outputGain -.26", "Gaps: spread .69, highOut .53, outputGain -.15",
    ],
    "relay-race": [
        "Bark: midFeed .55, highFeed .74, outputGain -.17", "Clutch: fold .38, lowMid .37",
        "Cross: highSplit -.22, highFeed -.48", "Swerve: bias -.92, midHigh .66, highOut -.53",
        "Rush: mod1Speed .93, mod2Speed .93", "Rest: motion -.89, highFeed -.54, highOut -.28",
        "Sub: lowOut .56, lowFeed .27, outputGain -.31", "Flank: spread .83, highOut .53, outputGain -.15",
    ],
    "skip-glass": [
        "Chime: highFeed .81, midFeed .34, outputGain -.2", "Spray: edge .76, bias .82, fold .29",
        "Skip: mod1Swing .83, mod2Swing .83, highOut -.65", "Throb: lowMid .58, lowFeed .35, outputGain -.12",
        "Sparks: fold .47", "Still: motion -.77, midOut .35",
        "Bloom: highSplit -.34, midFeed -.49", "Outside: spread .77, highOut .49, outputGain -.2",
    ],
    "init": [
        "Chrome: highFeed .55",
        "Glue: lowMid .85, midOut -.46",
        "Fury: drive .55",
        "Even: bias .78, drive .41",
        "Fray: fold .8",
        "Chest: lowSplit .18, lowOut .55, outputGain -.32",
        "Bark: midFeed .42",
        "Spread: spread 1, highFeed .55, lowHigh -.47",
    ],
    "carbon-arc": [
        "Frost: highFeed .55, highSplit -.08", "Scorch: edge .3, fold .48, outputGain .34",
        "Thump: lowOut .38, lowFeed .22, outputGain -.25", "Suture: lowMid .95, trio .55",
        "Flicker: mod1Speed .9, motion .45, midOut -.47", "Cut: midOut -.85", "Balance: bias -.93, highOut -.37",
        "Veil: spread -.9, mix -.62",
    ],
    "glass-elevator": [
        "Crystal: highOut .65, mix .3", "Amber: bias .95, midFeed .23, lowOut .54, outputGain -.23",
        "Glisten: fold .53, drive .34", "Wool: lowMid .7, highFeed -.82",
        "Round: lowSplit -.24, mix .25, highOut -.82", "Grit: edge .86, drive .7",
        "Cloud: midOut -.88, lowOut .11", "Air: highSplit -.21, spread -.8, highFeed .64",
    ],
    "foil-teeth": [
        "Lid: highOut -.97, highSplit .14, highFeed -.6", "Snarl: bias .7",
        "Fangs: fold -.36, edge -.65, outputGain -.45", "Jaws: midHigh -.93, trio .7",
        "Floor: lowFeed .68, lowOut .32", "Clutch: lowMid .9", "Chase: mod1Speed -.85, motion .45, outputGain -.12",
        "Ghost: mix -.71, spread .98, outputGain -.47",
    ],
    "slow-match": [
        "Halo: highFeed .64", "Tape: bias .72, drive .37, midFeed .53",
        "Squeeze: lowMid -.72, drive .58, lowFeed .37, outputGain -.2", "Open: midFeed .55",
        "Honey: lowOut .62, highOut -.45, outputGain -.38", "Fuzz: fold .48, trim -.15, drive .63",
        "Smile: midOut -.86, lowSplit .14", "Fringe: midHigh -.74, spread .92, highSplit -.17, highFeed .64",
    ],
    "copper-coil": [
        "Shine: highOut .76, highSplit -.15", "Core: lowFeed .61, midFeed -.34",
        "Rust: fold .58", "Tongue: bias -.95, lowSplit .22",
        "Hammer: edge .61, midFeed .38", "Pull: lowMid -.87, midFeed -.53",
        "Pulse: mod1Speed .9, motion .4, fold .25", "Hollow: spread .8, midOut -.96",
    ],
    "salt-mirror": [
        "Mist: highFeed -.9, highSplit -.16", "Flare: bias .98, midFeed .47, mix .27",
        "Surge: lowMid .78, trio .7, mix .29", "Ripple: mod1Speed .93, motion .45, drive .59",
        "Glass: highFeed .71", "Swell: lowSplit -.28, lowOut .5, outputGain -.2",
        "Bend: fold .66", "Distant: mix -.55, spread -.87, highOut -.8",
    ],
    "top-floor": [
        "Glow: highFeed .58, highSplit -.18", "Sub: lowFeed .5, outputGain -.25",
        "Rustle: bias -.75, highOut -.74", "Soft: highFeed -.89, edge -.69",
        "Rush: drive .55, mix .15", "Fur: fold .37",
        "Dry: mix -.79", "Width: spread .93, lowHigh .71, midOut -.62",
    ],
    "sidewinder": [
        "Flash: highOut .58, outputGain -.29", "Sting: fold .44, bias .6",
        "Jaw: lowMid .83", "Carve: midOut -.81, highSplit .16",
        "Crawl: mod1Speed -.95", "Snap: edge .48, bias -.78, highFeed -.51",
        "Brake: motion -.5, midFeed -.4, highOut -.57", "Ground: lowHigh -.92, spread -.9",
    ],
    "black-coffee": [
        "Steam: highFeed .95, mix .45", "Smoke: highSplit -.13, highOut -.82, mix .45",
        "Burn: drive .8, mix .42", "Swirl: lowSplit .19, lowOut -.71",
        "Gulp: midFeed .74, lowMid .79", "Grind: fold .68, mix .47",
        "Stain: bias -.99, edge .8, drive .53, mix .32", "Spark: highFeed .62, spread 1, lowHigh .9, mix .4",
    ],
    "afterimage": [
        "Crush: highSplit -.22, highOut -.62", "Lag: mod1Speed -.84, motion .39, highFeed -.58",
        "Ghost: fold -.5, bias .46, outputGain -.75", "Solid: lowMid -.68, trio -.31",
        "Lift: lowOut -.95, lowFeed -.58", "Impact: edge .44, lowFeed .43",
        "Acid: midHigh .83, midFeed -.6", "Shroud: mix -.59, spread .8, outputGain -.55",
    ],
    "night-tube": [
        "Wake: highFeed .88", "Plunge: lowSplit .27, lowOut -.44",
        "Fierce: fold .52", "Rim: edge .89, drive .5",
        "Soft: lowFeed -.6, mix -.41", "Lip: bias -.97, edge .78, midOut -.29",
        "Nasal: midOut .64, highSplit .21, outputGain -.2", "Flick: spread .95, lowHigh .87",
    ],
    "cut-glass": [
        "Sparkle: highOut .62", "Grain: drive .65, bias -.5",
        "Cavity: midOut -.94", "Melt: lowMid -.87, edge -.78, highFeed -.47",
        "Shape: lowSplit .26, lowOut -.63", "Brittle: fold .57",
        "Velvet: bias .98, drive .35", "Widen: spread .9, midHigh -.6, highFeed .66",
    ],
    "red-shift": [
        "Heat: highFeed .71", "Slide: highSplit -.21, lowSplit .18, highFeed -.57",
        "Crack: bias .91, edge .49, fold .21", "Race: mod1Speed .9, midOut -.63",
        "Roll: lowMid .61, lowSplit .14", "Drop: fold .66",
        "Space: midOut -.89", "Orbit: spread .99, lowHigh -.53, trio .85, outputGain -.12",
    ],
    "split-current": [
        "Edge: highFeed .55, edge .66, highOut .42, outputGain -.23", "Pair: lowMid .95, midFeed -.39",
        "Sizzle: lowHigh .96, highOut -.59", "Bite: midHigh .96, midOut .51, outputGain -.18", "Knot: trio .97, bias .43",
        "Grind: fold .69", "Weight: lowSplit .18, lowFeed .4", "Dry: mix -.94",
    ],
    "all-in": [
        "Light: highFeed .76", "Push: drive .65",
        "Bend: bias .96", "Grit: edge .86, fold .39",
        "Punch: lowMid -.95, lowOut .48, outputGain -.34", "Shine: lowHigh -.86, highSplit -.15, highFeed .56, outputGain -.25",
        "Fracture: trio -.99, midHigh -.8, fold .46", "Width: spread .95, highOut .53, outputGain -.31",
    ],
}


def rewritten(key, preset):
    score = SCORES[key]
    rest(preset["params"])
    return set_macros(preset, names_of(score), own_routes(preset) + line_routes(score))


if __name__ == "__main__":
    sys.exit(main(PRESETS, rewritten, table=SCORES, slots=32, free=4))
