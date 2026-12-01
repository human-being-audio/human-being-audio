// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <hba/kit/model.h>
#include <hba/ui/accessible_controls.h>

#include "vl/engine.h"
#include "vl/params.h"
#include "vl/preset.h"

#include <string>
#include <vector>

namespace vl::ui {

using PresetInfo = hba::kit::PresetInfo;

// Valence's model: its own typed interface (the plugin and the harness implement this), and the
// studio kit's interface on top, implemented once here by forwarding (ui/src/kit_model.cpp).
class Model : public hba::kit::Model, public hba::ui::PresetMenuHost {
  public:
    ~Model() override = default;
    using hba::kit::Model::begin;
    using hba::kit::Model::beginJoined;
    using hba::kit::Model::beginNudge;
    using hba::kit::Model::beginPair;
    using hba::kit::Model::end;
    using hba::kit::Model::endPair;
    using hba::kit::Model::get;
    using hba::kit::Model::set;

    virtual float get(ParamId id) const = 0;
    virtual void begin(ParamId id) = 0;
    virtual void beginNudge(ParamId id) { begin(id); }
    virtual void beginPair(ParamId a, ParamId b) {
        begin(a);
        begin(b);
    }
    // Opens a second parameter's gesture inside one already begun, as part of the same undo step.
    virtual void beginJoined(ParamId id) { begin(id); }
    virtual void set(ParamId id, float real) = 0;
    virtual void end(ParamId id) = 0;
    virtual void endPair(ParamId a, ParamId b) {
        end(a);
        end(b);
    }

    // ---- The studio kit's interface, forwarded to the typed one above ----------------------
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
    int sourceCount() const final { return static_cast<int>(ModSource::count); }
    hba::kit::SourceInfo source(int s) const final;
    bool sourceLevel(int s, float& value) const final;
    float reach(int param) const final;
    std::string_view destGroup(int param) const final;
    std::string destName(int param) const final;
    std::vector<int> destinations() const final;
    std::vector<std::string> destGroupOrder() const final;
    int routeSlots() const final { return kModSlotCount; }
    hba::kit::Route route(int slot) const final;
    void setRoute(int slot, const hba::kit::Route& route) final;
    void wiredRoutes(int param, std::vector<hba::kit::RouteView>& out) const final;
    int wiredRouteCount(int source) const final;
    float wiredKey() const final;
    bool sounding() const final;
    int macroCount() const final { return kMacroCount; }
    int macroParam(int k) const final { return static_cast<int>(ParamId::macro1) + k; }
    int macroSource(int k) const final { return static_cast<int>(ModSource::macro1) + k; }
    int curveCount() const final { return kLfoLaneCount; }
    hba::dsp::Curve curve(int index) const final { return customLfoCurve(index); }
    std::string curveName(int index) const final { return index == 0 ? "LFO 1" : "LFO 2"; }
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
    void setCurve(int index, const hba::dsp::Curve& c) final { setCustomLfoCurve(index, c); }
    void setCurveSingleStep(int index, const hba::dsp::Curve& c) final { setCustomLfoCurveSingleStep(index, c); }
    std::vector<hba::kit::Shape> userShapes() const final;
    bool setUserShapes(const std::vector<hba::kit::Shape>& shapes) final;

    virtual hba::dsp::Curve customLfoCurve(int lane) const {
        const auto defs = defaultLfoCurves();
        return defs[static_cast<std::size_t>(std::clamp(lane, 0, kLfoLaneCount - 1))];
    }
    virtual void setCustomLfoCurve(int /*lane*/, const hba::dsp::Curve& /*curve*/) {}
    virtual void setCustomLfoCurveSingleStep(int lane, const hba::dsp::Curve& curve) {
        beginCurveEdit();
        setCustomLfoCurve(lane, curve);
    }

    // The user's saved LFO shapes (the factory ones belong to the editor). The editor reads the
    // list fresh, edits it and hands it back whole; false means it could not be kept.
    virtual std::vector<CurveShape> userCurves() const { return {}; }
    virtual bool setUserCurves(const std::vector<CurveShape>& /*shapes*/) { return false; }

    virtual ModSlot modSlot(int /*index*/) const { return ModSlot{}; }
    virtual void setModSlot(int /*index*/, const ModSlot& /*slot*/) {}
    virtual std::string userWavName() const { return {}; }
    // Macro names, favourites, presets and history are the kit's (hba::kit::Model).

    // Per-stage signal history for the spectral bench; null when no engine is attached.
    virtual const StageScope* stageScope() const { return nullptr; }
    virtual double sampleRate() const { return 48000.0; }

    virtual const TelemetrySnapshot& visuals() = 0;

    // The parameter values a preset would load, for previews. False if unavailable.
    virtual bool presetParams(int /*index*/, Params& /*out*/) const { return false; }
};

} // namespace vl::ui
