// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// One cycle of the complex oscillator for the editor to draw, played by the voice's own layer.
#pragma once

#include "vr/params.h"

#include <array>
#include <memory>
#include <optional>

namespace vr {

namespace dsp {
struct ComplexOscLayer;
}

class OscPicture {
  public:
    static constexpr int kPoints = 257;   // one nominal carrier cycle, both ends included
    static constexpr int kLoopCycles = 8; // how far into the note the Feedback shape is drawn

    struct Settings {
        OscShape shape = OscShape::sine;
        XModMode xmod = XModMode::tzFm;
        double symmetry = 0.5;
        double ratio = 1.0; // the modulator's frequency over the carrier's
        double fmIndex = 0.0;
        double feedback = 0.0;
        double modLevel = 0.0;
        bool operator==(const Settings&) const = default;
    };
    static Settings settingsOf(const Params& played);

    struct Wave {
        std::array<float, kPoints> main{};
        std::array<float, kPoints> modulator{};
    };

    OscPicture();
    ~OscPicture();
    OscPicture(OscPicture&&) noexcept;
    OscPicture& operator=(OscPicture&&) noexcept;

    // A low note soon after it is struck; played again only when a setting has moved.
    const Wave& of(const Settings& settings);

  private:
    std::unique_ptr<dsp::ComplexOscLayer> layer_;
    std::optional<Settings> drawn_;
    Wave wave_{};
};

} // namespace vr
