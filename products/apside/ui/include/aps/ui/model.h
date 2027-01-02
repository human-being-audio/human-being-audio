// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Everything the Apside UI reads and writes across the plugin boundary (JUCE host or off-screen harness).
#pragma once

#include "aps/filter_law.h"
#include "aps/modulation.h"
#include "aps/param_help.h"
#include "aps/params.h"
#include "aps/telemetry.h"

#include <hba/kit/typed_model.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace aps::ui {

using PresetInfo = hba::kit::PresetInfo;

enum class BounceState : std::uint8_t { idle, rendering, ready, failed };

struct Kit {
    using Matrix = aps::Matrix;
    using Params = aps::Params;
    using Motion = MotionTraits;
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

    virtual const TelemetrySnapshot& visuals() const = 0;

    virtual void setTouchPlay(bool /*active*/, int /*midiNote*/, int /*chordMode*/ = 0) {}
    virtual BounceState bounceState() const { return BounceState::idle; }
    virtual void prepareWavBounce(bool /*force*/ = false) {}
    virtual void startWavDrag() {}

    Params playedTone() const;

    double sampleRate() const { return std::max(8000.0, static_cast<double>(visuals().sampleRate)); }
    int oversampling() const { return std::max(1, visuals().oversampling); }
    double tempo() const {
        const double bpm = static_cast<double>(visuals().bpm);
        return (bpm >= 20.0 && bpm <= 400.0) ? bpm : 120.0;
    }

    double probeToneDb(const Params& p, double hz) const;
    double probeMonoLowDb(const Params& p, double hz) const;
    double probeMonoHighDb(const Params& p, double hz) const;

    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;
    bool sounding() const final { return visuals().active; }

    float reportedSource(int s) const { return visuals().source[static_cast<std::size_t>(s)]; }
    float reportedPlayed(ParamId id) const { return visuals().modulated[id]; }
    hba::kit::LaneReport reportedLane(int m) const;
    ModSourceValues sourcesAtRest(const Params& set) const;
};

} // namespace aps::ui
