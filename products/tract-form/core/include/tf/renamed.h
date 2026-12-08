// SPDX-License-Identifier: AGPL-3.0-or-later
// What Tract Form renamed, by what its presets, sessions and favourites saved before.
#pragma once

#include <hba/core/preset_json.h>

#include <array>

namespace tf {

inline constexpr std::array<hba::core::Renamed, 3> kRenamedLabels{{
    {"Buchla", "West Fold"},
    {"MS-20", "Sallen-Key"},
    {"PD", "Soft PD"},
}};

inline constexpr std::array<hba::core::Renamed, 27> kRenamedPresets{{
    {"Chrome Rasp", "Phonk Drift Bass"},
    {"Clockwork", "Deep Pulse Roller"},
    {"Coil Spit", "IDM Hollow Tri"},
    {"Digital Wrap Cyber Vowel", "Glass Formant Bass"},
    {"Free Choir Reese", "Velvet Choir Bass"},
    {"Gear Train", "Triplet Dub Roller"},
    {"Gossip Box", "Silky Vocal Glide"},
    {"Grinder", "Jungle Sub Saw"},
    {"Iron Clip", "Warm Tape Reese"},
    {"Metal Comb Neuro", "Dub Comb Bass"},
    {"Molten Cog", "UKG Organ Sub"},
    {"Mutter", "Dark Chest Vowel"},
    {"Neuro Whip", "Snap Whip"},
    {"Post-P1 Acid Tract", "Acid Line 303"},
    {"Ratchet Loop", "Broken Beat Roller"},
    {"Rectifier Octave Growl", "Deep Techno Rumble"},
    {"Rivet Gun", "Tech House Punch"},
    {"Scrapyard Jaw", "Synthwave Octave"},
    {"Shear Pin", "Hip-Hop Warm Mono"},
    {"Soft Bounce Neuro Reese", "Soft Bounce Reese"},
    {"Squelch Ladder", "Warm Ladder Bass"},
    {"Stair Climb", "Formant Chord Swell"},
    {"Static Maw", "Dreamwave Chorus"},
    {"Throat Wobble", "Liquid Vowel Tide"},
    {"Vowel Pump", "Breath Reed Bass"},
    {"West Coast Reese", "Rubber 101 Bass"},
    {"Yawn Gate", "Singing Cellar"},
}};

// Favourites by "Category/Name".
inline constexpr std::array<hba::core::Renamed, 36> kRenamedFavourites{{
    {"Motion/Analog Glide Roller", "Rollers/Analog Glide Roller"},
    {"Motion/Clockwork", "Rollers/Deep Pulse Roller"},
    {"Motion/Gear Train", "Rollers/Triplet Dub Roller"},
    {"Motion/Ratchet Loop", "Rollers/Broken Beat Roller"},
    {"Motion/Retrig Phaser", "Rollers/Retrig Phaser"},
    {"Motion/Stair Climb", "Vocal/Formant Chord Swell"},
    {"Neuro/Chrome Rasp", "Classic/Phonk Drift Bass"},
    {"Neuro/Coil Spit", "Classic/IDM Hollow Tri"},
    {"Neuro/Grinder", "Classic/Jungle Sub Saw"},
    {"Neuro/Metal Comb Neuro", "Classic/Dub Comb Bass"},
    {"Neuro/Molten Cog", "Classic/UKG Organ Sub"},
    {"Neuro/Post-P1 Acid Tract", "Classic/Acid Line 303"},
    {"Neuro/Rectifier Octave Growl", "Classic/Deep Techno Rumble"},
    {"Neuro/Rivet Gun", "Classic/Tech House Punch"},
    {"Neuro/Scrapyard Jaw", "Classic/Synthwave Octave"},
    {"Neuro/Shear Pin", "Classic/Hip-Hop Warm Mono"},
    {"Neuro/Squelch Ladder", "Classic/Warm Ladder Bass"},
    {"Neuro/Static Maw", "Classic/Dreamwave Chorus"},
    {"Neuro/West Coast Reese", "Classic/Rubber 101 Bass"},
    {"Pluck & Stab/Neuro Whip", "Pluck & Stab/Snap Whip"},
    {"Reese/Dark Techstep Roller", "Rollers/Dark Techstep Roller"},
    {"Reese/Iron Clip", "Reese/Warm Tape Reese"},
    {"Reese/Liquid Phaser Roller", "Rollers/Liquid Phaser Roller"},
    {"Reese/Liquid Velvet Roller", "Rollers/Liquid Velvet Roller"},
    {"Reese/Midnight Drift Roller", "Rollers/Midnight Drift Roller"},
    {"Reese/Soft Bounce Neuro Reese", "Reese/Soft Bounce Reese"},
    {"Reese/Two Saw Roller", "Rollers/Two Saw Roller"},
    {"Talk/Digital Wrap Cyber Vowel", "Vocal/Glass Formant Bass"},
    {"Talk/Free Choir Reese", "Vocal/Velvet Choir Bass"},
    {"Talk/Gossip Box", "Vocal/Silky Vocal Glide"},
    {"Talk/Mutter", "Vocal/Dark Chest Vowel"},
    {"Talk/Speaking Pipe", "Vocal/Speaking Pipe"},
    {"Talk/Throat Formant", "Vocal/Throat Formant"},
    {"Talk/Throat Wobble", "Vocal/Liquid Vowel Tide"},
    {"Talk/Vowel Pump", "Vocal/Breath Reed Bass"},
    {"Talk/Yawn Gate", "Vocal/Singing Cellar"},
}};

} // namespace tf
