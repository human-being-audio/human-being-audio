// SPDX-License-Identifier: GPL-3.0-or-later
// Everything the interface knows about the outside world, implemented once by the plugin over JUCE. On top of
// Livecut's own typed interface it is the studio kit's model (hba/kit/model.h), implemented by forwarding
// (ui/src/kit_model.cpp).
#pragma once

#include <hba/kit/model.h>
#include <hba/ui/accessible_controls.h>

#include "lc/bar_history.h"
#include "lc/modulation.h"
#include "lc/modulators.h"
#include "lc/params.h"
#include "lc/telemetry.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace lc::ui {

using PresetEntry = hba::kit::PresetInfo;

class Model : public hba::kit::Model, public hba::ui::PresetMenuHost {
  public:
    ~Model() override = default;
    using hba::kit::Model::begin;
    using hba::kit::Model::beginJoined;
    using hba::kit::Model::beginNudge;
    using hba::kit::Model::beginPair;
    using hba::kit::Model::end;
    using hba::kit::Model::endPair;
    using hba::kit::Model::format;
    using hba::kit::Model::get;
    using hba::kit::Model::param;
    using hba::kit::Model::set;

    // Real values, as lc/params.h has them. A gesture is begin, set as the hand moves, end: one undo step, opened at
    // begin (except for Cut and Latch, which a performer plays: lc::isPerformanceParameter).
    virtual float get(ParamId id) const = 0;
    virtual void begin(ParamId id) = 0;
    // A discrete step (wheel notch, arrow key): a burst on one control is one undo step.
    virtual void beginNudge(ParamId id) { begin(id); }
    // A second parameter's gesture inside an edit already begun: no undo step of its own.
    virtual void beginJoined(ParamId id) { begin(id); }
    virtual void beginPair(ParamId a, ParamId b) {
        begin(a);
        beginJoined(b);
    }
    virtual void set(ParamId id, float real) = 0;
    virtual void end(ParamId id) = 0;
    virtual void endPair(ParamId a, ParamId b) {
        end(a);
        end(b);
    }

    // The matrix (a matrix edit is one undo step: beginMatrixEdit, set slots, endMatrixEdit) and the Motion
    // modulators' drawn curves (beginCurveEdit, then set as the hand moves).
    virtual ModRoute modRoute(int slot) const = 0;
    virtual void setModRoute(int slot, const ModRoute& route) = 0;
    virtual hba::dsp::Curve modCurve(int mod) const = 0;
    virtual void setModCurve(int mod, const hba::dsp::Curve& curve) = 0;

    // What the engine reported, read once a frame (refreshVisuals).
    virtual const Telemetry& visuals() const = 0;

    // The stage's Cut button (Play: Held): pressed, and let go. A performance, not an undo step.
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
    virtual void dragRecentBars(int /*barCount*/) {}

    // A library fingerprint for preset `index`: a key for its content, and a job (run on a worker thread) that
    // renders the preset through the engine and measures it. False when it cannot be measured.
    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    // Every value as stored.
    Params setValues() const;
    ModRoutes routesNow() const;
    ModCurves curvesNow() const;
    // Every parameter as the engine plays it: while it cuts, what it reports (a hit-timed destination: what the
    // last block of cuts took); stopped, restParams().
    Params playedParams() const;
    // Stopped: the values as the routes take them with every source at rest (the macros where they are, the
    // modulators and the performer's sources at 0, Phrase 0, Random 0).
    const Params& restParams() const;
    // Whether the engine is cutting (the transport runs and the cutter has a phrase).
    bool cutting() const { return visuals().cutting; }

    int paramCount() const final { return static_cast<int>(kParamCount); }
    const hba::kit::ParamInfo& param(int id) const final;
    float get(int id) const final { return get(static_cast<ParamId>(id)); }
    void begin(int id) final { begin(static_cast<ParamId>(id)); }
    void beginNudge(int id) final { beginNudge(static_cast<ParamId>(id)); }
    void beginJoined(int id) final { beginJoined(static_cast<ParamId>(id)); }
    void beginPair(int a, int b) final { beginPair(static_cast<ParamId>(a), static_cast<ParamId>(b)); }
    void set(int id, float real) final { set(static_cast<ParamId>(id), real); }
    void end(int id) final { end(static_cast<ParamId>(id)); }
    void endPair(int a, int b) final { endPair(static_cast<ParamId>(a), static_cast<ParamId>(b)); }
    std::string format(int id, float real) const final;
    std::optional<float> parse(int id, std::string_view text) const final;
    int sourceCount() const final { return kModSourceCount; }
    hba::kit::SourceInfo source(int s) const final;
    bool sourceLevel(int s, float& value) const final;
    float reach(int param) const final;
    std::optional<float> moved(int param, float base, float sum) const final;
    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;
    int routeSlots() const final { return kModSlotCount; }
    hba::kit::Route route(int slot) const final;
    void setRoute(int slot, const hba::kit::Route& route) final;
    bool routeLevel(int slot, float& value) const final;
    bool sounding() const final { return visuals().cutting; }
    int macroCount() const final { return kMacroCount; }
    int macroParam(int k) const final { return static_cast<int>(lc::macroParam(k)); }
    int macroSource(int k) const final { return static_cast<int>(lc::macroSource(k)); }
    int curveCount() const final { return kModCount; }
    std::string curveName(int index) const final { return "Mod " + std::to_string(index + 1); }
    hba::dsp::Curve curve(int index) const final { return modCurve(index); }
    void setCurve(int index, const hba::dsp::Curve& c) final { setModCurve(index, c); }
    bool curvePlayed(int index) const final;
    void playCurve(int index) final;
    float curvePhase(int index) const final;
    std::optional<hba::dsp::LaneTime> curveTime(int index) const final;
    bool curveClock(int index, double& clock) const final;
    bool curveSend(int index, float& value) const final;
    float curveDepth(int index) const final;
    std::string stockName(int index) const final;
    bool stockValue(int index, double phase, float& value) const final;
    hba::dsp::Curve stockCurve(int index) const final;
    bool setCurveQuarters(int index, double quarters) final;
    bool reportsPlayed(int id) const final { return modDestFor(static_cast<ParamId>(id)).has_value(); }
    float played(int id) final;
    // Changes with the values the routes play at rest, so a control or a picture redraws when a macro or a route
    // moves what it shows.
    float wiredKey() const final;

  private:
    mutable Params rest_ = Params::defaults();
    mutable Params restSet_ = Params::defaults();
    mutable ModRoutes restRoutes_{};
    mutable float restKey_ = 0.0f;
    mutable bool restValid_ = false;
};

} // namespace lc::ui
