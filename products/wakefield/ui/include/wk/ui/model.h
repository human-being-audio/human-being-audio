// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <hba/kit/typed_model.h>

#include "wk/modulation.h"
#include "wk/modulators.h"
#include "wk/param_help.h"
#include "wk/params.h"
#include "wk/telemetry.h"
#include "wk/wavefield_math.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace wk::ui {

using PresetInfo = hba::kit::PresetInfo;

struct Visuals {
    static constexpr int kSpectrumBands = 160;
    static constexpr int kEnvHistoryPoints = 96;

    TelemetrySnapshot engine{};
    std::array<float, kSpectrumBands> inputSpectrumDb{};
    std::array<float, kEnvHistoryPoints> envHistory{};
    float peakDbLeft = -100.0f;
    float peakDbRight = -100.0f;
    float inPeakDbLeft = -100.0f;
    float inPeakDbRight = -100.0f;
    float gainReductionDb = 0.0f;
    int latencySamples = 0;
};

struct Kit {
    using Matrix = wk::Matrix;
    using Params = wk::Params;
    using Motion = wk::Motion;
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
    virtual void strike(float amplitude = 1.6f) { (void)amplitude; }
    virtual void damp() {}
    virtual std::string backendDeviceName() const { return "CPU Reference"; }

    virtual const Visuals& visuals() const = 0;
    double sampleRate() const { return static_cast<double>(std::max(8000.0f, visuals().engine.sampleRate)); }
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
    ModSourceValues sourcesAtRest(const Params& set) const;
};

} // namespace wk::ui
