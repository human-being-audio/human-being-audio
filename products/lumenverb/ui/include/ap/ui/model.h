// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Everything Lumenverb's editor knows about the outside world. The plugin implements it over JUCE; the off-screen
// harness implements it with the real engine playing. It is the studio kit's model over
// Lumenverb's tables (hba/kit/typed_model.h).
#pragma once

#include <hba/kit/typed_model.h>

#include "ap/modulation.h"
#include "ap/modulators.h"
#include "ap/param_help.h"
#include "ap/params.h"
#include "ap/space.h"
#include "ap/telemetry.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ap::ui {

using PresetInfo = hba::kit::PresetInfo;

struct Visuals {
    static constexpr int kSpectrumBands = 160;

    TelemetrySnapshot engine{};
    std::array<float, kSpectrumBands> spectrumDb{};
    float peakDbLeft = -100.0f;
    float peakDbRight = -100.0f;
    float inPeakDbLeft = -100.0f;
    float inPeakDbRight = -100.0f;
    float gainReductionDb = 0.0f;
    int latencySamples = 0;
};

// What the studio kit reads of Lumenverb beyond its tables (hba/kit/typed_model.h).
struct Kit {
    using Matrix = ap::Matrix;
    using Params = ap::Params;
    using Motion = ap::Motion;
    static constexpr auto& help = kParamHelp;
    static constexpr int macros = kMacroCount;
    static constexpr bool via = true;
    static void engrave(const hba::kit::Engrave<ParamId>& engrave);
    static Params rest(const Params& set, const ModRoutes& routes, const ModSourceValues& sources);
};

class Model : public hba::kit::TypedModel<Model, Kit> {
  public:
    ~Model() override = default;

    virtual hba::dsp::Curve modCurve(int mod) const = 0;
    virtual void setModCurve(int mod, const hba::dsp::Curve& curve) = 0;

    virtual const Visuals& visuals() const = 0;
    double sampleRate() const { return static_cast<double>(std::max(8000.0f, visuals().engine.sampleRate)); }

    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    bool sounding() const final { return visuals().engine.active; }

    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;

    float reportedSource(int s) const { return visuals().engine.source[static_cast<std::size_t>(s)]; }
    float reportedPlayed(ParamId id) const { return visuals().engine.played[static_cast<std::size_t>(id)]; }
    hba::kit::LaneReport reportedLane(int m) const;
    // The modulators and the follower at rest, the MIDI sources where the engine holds them.
    ModSourceValues sourcesAtRest(const Params& set) const;
};

} // namespace ap::ui
