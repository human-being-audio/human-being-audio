// SPDX-License-Identifier: GPL-3.0-or-later
// What the kit shows of a player's library. Every editor source reads this through hba/kit/model.h, so it leaves the
// JSON codecs, and the JSON library's compile time, to user_library.h.
#pragma once

#include <hba/dsp/curve.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace hba::core {

// A fingerprint key belongs to a row only until the next scan. Saving over a preset can change
// the sound without changing its name, position or category.
struct PresetScan {
    std::uint64_t revision = 0;
    std::vector<std::optional<std::uint64_t>> printKeys;

    void changed() {
        ++revision;
        printKeys.clear();
    }
};

// A drawn shape the player saved, by name. `quarters` is the cycle length it was made for, in quarter notes
// (16: four bars); 0 when it fits any length.
struct NamedCurve {
    std::string name;
    hba::dsp::Curve curve;
    double quarters = 0.0;
    bool operator==(const NamedCurve&) const = default;
};

// The player's shapes and their favourite shapes, factory ones included ("Gates/Trance", "Yours/Mine").
struct ShapeLibrary {
    std::vector<NamedCurve> shapes;
    std::vector<std::string> favourites;
    bool operator==(const ShapeLibrary&) const = default;
};

} // namespace hba::core
