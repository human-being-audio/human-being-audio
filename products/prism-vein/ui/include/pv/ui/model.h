// SPDX-License-Identifier: AGPL-3.0-or-later
// Everything the interface knows about the outside world. The plugin implements it over JUCE; the off-screen
// harness implements it with the real engine playing. On top of Prism Vein's own typed interface it is the studio
// kit's model (hba/kit/model.h), implemented once by forwarding (ui/src/kit_model.cpp).
#pragma once

#include <hba/kit/model.h>
#include <hba/ui/accessible_controls.h>

#include "pv/chords.h"
#include "pv/modulation.h"
#include "pv/modulators.h"
#include "pv/params.h"
#include "pv/telemetry.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace pv::ui {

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

    // ---- Prism Vein's typed interface (the plugin and the harness implement this) ---------------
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

    // The four chords. Each change is one undo step (one that changes nothing leaves none).
    virtual Chords chords() const = 0;
    virtual void setChord(int slot, const Chord& chord) = 0;
    // The chord the held MIDI notes make, into a slot (one undo step); false when none are held.
    virtual bool captureHeldChord(int /*slot*/) { return false; }

    // What the engine reported, read once a frame (refreshVisuals).
    virtual const TelemetrySnapshot& visuals() const = 0;
    double sampleRate() const { return static_cast<double>(std::max(8000.0f, visuals().sampleRate)); }

    // A library fingerprint for preset `index`: a key for its content and a job (run on a worker thread) that
    // renders the preset through the engine and measures it.
    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    // Every parameter as the engine plays it: while it sounds, what it reports (the routes applied); at rest,
    // restParams(). Every picture draws from these.
    Params playedParams() const;
    // At rest: the routes as they stand with nothing heard (the macros where they are set, every other source at 0).
    // Worked out again when a value or a route changes.
    const Params& restParams() const;
    Params setValues() const;
    // The value to store for `id` so that it plays at `target` at rest, through the routes (found along the
    // parameter's range, in log on a log range): the nearest it can reach when the target is out of reach.
    float throughRoutes(ParamId id, double target) const;
    // The chord's voices as the engine plays them (from the telemetry while it sounds; else the slot the editor
    // shows, voiced and tuned as the engine would).
    Voices playedVoices() const;

    // ---- The studio kit's interface, forwarded to the typed one above (kit_model.cpp) -------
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
    bool sounding() const final { return visuals().sounding; }
    int macroCount() const final { return kMacroCount; }
    int macroParam(int k) const final { return static_cast<int>(pv::macroParam(k)); }
    int macroSource(int k) const final { return static_cast<int>(pv::macroSource(k)); }
    int curveCount() const final { return kModCount; }
    std::string curveName(int index) const final { return "Mod " + std::to_string(index + 1); }
    hba::dsp::Curve curve(int index) const final;
    void setCurve(int index, const hba::dsp::Curve& c) final;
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

  protected:
    void invalidateRest() const { restValid_ = false; }

  private:
    ModRoutes routesNow() const;

    mutable Params rest_ = Params::defaults();
    mutable Params restSet_ = Params::defaults();
    mutable ModRoutes restRoutes_{};
    mutable float restKey_ = 0.0f;
    mutable bool restValid_ = false;
};

} // namespace pv::ui
