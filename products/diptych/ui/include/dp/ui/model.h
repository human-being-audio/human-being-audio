// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Everything the interface knows about the outside world. The plugin implements it over JUCE; the off-screen harness
// implements it with the real engine playing. It is the studio kit's model over Diptych's tables
// (hba/kit/typed_model.h).
#pragma once

#include <hba/kit/typed_model.h>

#include "dp/circuit.h"
#include "dp/modulation.h"
#include "dp/modulators.h"
#include "dp/param_help.h"
#include "dp/params.h"
#include "dp/telemetry.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace dp::ui {

using PresetInfo = hba::kit::PresetInfo;

// What the editor reads once a frame: the engine's report, and the meter and spectra the plugin measures from the
// audio it passed (sample peaks with the shared ballistics; the spectra Hann-windowed 4096-point FFTs in dBFS, a
// full-scale sine reading 0 dB).
struct Visuals {
    static constexpr int kSpectrumBands = 160;
    static constexpr int kEnvHistoryPoints = 96;

    TelemetrySnapshot engine{};
    std::array<float, kSpectrumBands> inputSpectrumDb{}; // the input, before the filters
    std::array<float, kEnvHistoryPoints> envHistory{};   // the follower, newest last, one point a frame
    float peakDbLeft = -100.0f;
    float peakDbRight = -100.0f;
    float inPeakDbLeft = -100.0f;
    float inPeakDbRight = -100.0f;
    float gainReductionDb = 0.0f;
    int latencySamples = 0;
};

// What the studio kit reads of Diptych beyond its tables (hba/kit/typed_model.h).
struct Kit {
    using Matrix = dp::Matrix;
    using Params = dp::Params;
    using Motion = dp::Motion;
    static constexpr auto& help = kParamHelp;
    static constexpr int macros = kMacroCount;
    static constexpr bool via = true;
    static void engrave(const hba::kit::Engrave<ParamId>& engrave);
    static Params rest(const Params& set, const ModRoutes& routes, const ModSourceValues& sources);
};

class Model : public hba::kit::TypedModel<Model, Kit> {
  public:
    ~Model() override = default;

    // The Motion modulators' drawn curves (beginCurveEdit, then set as the hand moves).
    virtual hba::dsp::Curve modCurve(int mod) const = 0;
    virtual void setModCurve(int mod, const hba::dsp::Curve& curve) = 0;

    virtual const Visuals& visuals() const = 0;
    // The rate the engine runs at (the filters run at it times Quality), so a picture of a filter draws the digital
    // filter that plays.
    double sampleRate() const { return static_cast<double>(std::max(8000.0f, visuals().engine.sampleRate)); }
    int oversampling() const { return std::max(1, visuals().engine.oversampling); }
    double filterRate() const { return sampleRate() * static_cast<double>(oversampling()); }

    // A library fingerprint for preset `index`: a key for its content, and a job (run on a worker thread) that
    // renders the preset through the engine and measures it. False when it cannot be measured.
    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;
    bool sounding() const final { return visuals().engine.active; }

    float reportedSource(int s) const { return visuals().engine.source[static_cast<std::size_t>(s)]; }
    float reportedPlayed(ParamId id) const { return visuals().engine.played[static_cast<std::size_t>(id)]; }
    hba::kit::LaneReport reportedLane(int m) const;
    // The modulators and the follower at rest, the MIDI sources where the engine holds them.
    ModSourceValues sourcesAtRest(const Params& set) const;
};

} // namespace dp::ui
