// SPDX-License-Identifier: GPL-3.0-or-later
// Everything the interface knows about the outside world, implemented once by the plugin over JUCE. It is the studio
// kit's model over Livecut's tables (hba/kit/typed_model.h).
#pragma once

#include <hba/kit/typed_model.h>

#include "lc/bar_history.h"
#include "lc/modulation.h"
#include "lc/modulators.h"
#include "lc/param_help.h"
#include "lc/params.h"
#include "lc/telemetry.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace lc::ui {

using PresetEntry = hba::kit::PresetInfo;

// What the studio kit reads of Livecut Redux beyond its tables (hba/kit/typed_model.h).
struct Kit {
    using Matrix = lc::Matrix;
    using Params = lc::Params;
    struct Motion {
        static constexpr int count = kModCount;
        static constexpr auto& rates = kModRateQuarters;
        using Field = ModField;
    };
    static constexpr auto& help = kParamHelp;
    static constexpr int macros = kMacroCount;
    static void engrave(const hba::kit::Engrave<ParamId>& engrave);
    static Params rest(const Params& set, const ModRoutes& routes, const ModSourceValues& sources);
};

class Model : public hba::kit::TypedModel<Model, Kit> {
  public:
    ~Model() override = default;

    // The Motion modulators' drawn curves (beginCurveEdit, then set as the hand moves).
    virtual hba::dsp::Curve modCurve(int mod) const = 0;
    virtual void setModCurve(int mod, const hba::dsp::Curve& curve) = 0;

    // What the engine reported, read once a frame (refreshVisuals).
    virtual const Telemetry& visuals() const = 0;

    // The stage's Cut button (Play: Held): pressed, and let go. A performance, not an undo step.
    virtual void setPad(int) {}
    virtual void setCutHeld(bool held) = 0;
    // A new seed, so every phrase cuts a new way: one undo step. Plus back/forward history across seeds tried.
    virtual void reseed() = 0;
    virtual bool canStepSeed(int /*delta*/) const { return false; }
    virtual void stepSeed(int /*delta*/) {}

    // The last whole phrase as it was cut, kept by the plugin: whether there is one, and a drag of it out of the
    // plugin as a WAV (to the host's arrangement or the desktop).
    virtual bool phraseKept() const { return false; }
    virtual void dragKeptPhrase() {}

    // Rolling Bar Capture: up to 16 recent audio bars + 4 pinned clips, click-to-audition, and multi-bar WAV drag-out.
    virtual std::uint64_t barHistoryRevision() const { return 0; }
    virtual bool hasAnyBar() const { return false; }
    virtual lc::BarHistoryView barHistory() const { return {}; }
    virtual void togglePinBar(std::uint64_t /*serial*/) {}
    virtual void unpinBar(std::uint64_t /*pinId*/) {}
    virtual void auditionBar(std::uint64_t /*id*/, bool /*isPin*/) {}
    virtual void stopAudition() {}
    virtual void dragBarRange(std::uint64_t /*fromSerial*/, std::uint64_t /*toSerial*/) {}
    virtual void dragPinnedBar(std::uint64_t /*pinId*/) {}
    virtual void dragHit(std::uint64_t, bool, double) {}
    virtual void dragPadTake() {}
    virtual void dragRecentBars(int /*barCount*/) {}

    // A library fingerprint for preset `index`: a key for its content, and a job (run on a worker thread) that
    // renders the preset through the engine and measures it. False when it cannot be measured.
    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    ModCurves curvesNow() const;
    // Whether the engine is cutting (the transport runs and the cutter has a phrase).
    bool cutting() const { return visuals().cutting; }

    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;
    bool sounding() const final { return visuals().cutting; }
    // Stopped, the modulators' time as the routes move their own settings with every source at rest.
    std::optional<hba::dsp::LaneTime> curveTime(int index) const final;

    float reportedSource(int s) const { return visuals().sources[static_cast<std::size_t>(s)]; }
    float reportedPlayed(ParamId id) const { return visuals().played[static_cast<std::size_t>(id)]; }
    hba::kit::LaneReport reportedLane(int m) const;
    // The macros where they are, the modulators and the performer's sources at 0, Phrase 0, Random 0.
    ModSourceValues sourcesAtRest(const Params& set) const { return restingSources(set); }
};

} // namespace lc::ui
