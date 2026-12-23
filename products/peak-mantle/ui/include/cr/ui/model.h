// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Everything Peak Mantle's editor knows about the outside world. The plugin implements it over JUCE; the off-screen
// harness implements it with the real engine playing. It is the studio kit's model over
// Peak Mantle's tables (hba/kit/typed_model.h).
#pragma once

#include <hba/kit/typed_model.h>

#include "cr/crest.h"
#include "cr/modulation.h"
#include "cr/modulators.h"
#include "cr/param_help.h"
#include "cr/params.h"
#include "cr/telemetry.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace cr::ui {

using PresetInfo = hba::kit::PresetInfo;

struct Visuals {
    TelemetrySnapshot engine{};
    float peakDbLeft = -100.0f;
    float peakDbRight = -100.0f;
    float inPeakDbLeft = -100.0f;
    float inPeakDbRight = -100.0f;
    float gainReductionDb = 0.0f;
    int latencySamples = law::precisionLatencySamples(48000.0);
};

// The horizon as the editor shows it: the engine's columns as they come. Some hosts stop calling an effect once its
// track is silent, which leaves the engine's last report standing. The history then takes in silence at the editor's
// own time, as it would had the host gone on, and comes to rest with the meters no block will move again.
class HorizonHistory {
  public:
    // Longer than the longest block a host plays, 8192 samples at 32 kHz.
    static constexpr double kStandsStill = 0.3;

    void follow(Visuals& visuals, double secondsSinceLast);

  private:
    void push(float in, float chirp, float out, float lufs);

    std::array<float, kHorizonHistory> in_{}, chirp_{}, out_{};
    std::array<float, kHorizonHistory> lufs_ = kSilentLoudness;
    int head_ = 0;
    std::uint32_t shown_ = 0;
    std::uint32_t taken_ = 0;
    double still_ = 0.0;
    int silent_ = 0;
};

// What the studio kit reads of Peak Mantle beyond its tables (hba/kit/typed_model.h).
struct Kit {
    using Matrix = cr::Matrix;
    using Params = cr::Params;
    using Motion = cr::Motion;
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

} // namespace cr::ui
