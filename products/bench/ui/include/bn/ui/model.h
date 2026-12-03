// SPDX-License-Identifier: AGPL-3.0-or-later
// Bench UI model interface extending hba::kit::Model with 3-lane structural telemetry,
// interactive Drawable Poly-ADAA2 LUT transfer curve state, and offline WAV export.
#pragma once

#include "bn/engine.h"
#include "bn/lut_adaa.h"
#include "bn/modulation.h"
#include "bn/modulators.h"
#include "bn/params.h"

#include <hba/kit/model.h>
#include <hba/ui/accessible_controls.h>

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace bn::ui {

struct Visuals {
    float peakDbLeft = -100.0f;
    float peakDbRight = -100.0f;
    float rms = 0.0f;
    float gainReductionDb = 0.0f; // Positive dB of gain reduction (>= 0)
    bool sounding = false;

    double bpm = 128.0;
    double sampleRate = 48000.0;
    int osFactor = 2;
    int latencySamples = 2151;

    std::array<float, kLaneCount> laneLevel{};
    std::array<float, kLaneCount> laneEnv{};
    std::array<float, kSpectrumBins> specA{};
    std::array<float, kSpectrumBins> specB{};
    std::array<float, kSpectrumBins> specC{};

    float lutProbeIn = 0.0f;
    float lutProbeOut = 0.0f;
    float centroidFollow = 0.5f;
    float fluxFollow = 0.0f;

    std::array<float, kModCount> modPhases{};
    std::array<hba::dsp::LaneTime, kModCount> modTimes{};
    std::array<double, kModCount> modClocks{};
    std::array<float, kModSourceCount> sourceValues{};
    std::array<float, kModDestCount> playedDests{};
    std::array<float, kModSlotCount> routeLevels{};
};

enum class ExportState { idle, rendering, ready, failed };

using PresetInfo = hba::kit::PresetInfo;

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

    virtual float get(ParamId id) const = 0;
    virtual void begin(ParamId id) = 0;
    virtual void beginNudge(ParamId id) { begin(id); }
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

    virtual ModRoute modRoute(int slot) const = 0;
    virtual void setModRoute(int slot, const ModRoute& route) = 0;
    virtual Curve modCurve(int mod) const = 0;
    virtual void setModCurve(int mod, const Curve& curve) = 0;

    // ---- Drawable Poly-ADAA2 Transfer Curve ----
    virtual MapCurve lutCurve() const = 0;
    virtual void setLutCurve(const MapCurve& curve) = 0;
    virtual void beginLutEdit() { beginCurveEdit(); }
    virtual void endLutEdit() {}
    virtual std::uint64_t lutRevision() const { return 0; }

    virtual const Visuals& visuals() = 0;
    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    // ---- Drag-out WAV export ----
    virtual ExportState exportState() const { return ExportState::idle; }
    virtual void bounceExport() {}
    virtual void dragExportedFile() {}

    // ---- Studio kit Model forwarding (implemented in kit_model.cpp) ----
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
    bool sounding() const final;
    int macroCount() const final { return kMacroCount; }
    int macroParam(int k) const final { return static_cast<int>(bn::macroParam(k)); }
    int macroSource(int k) const final { return static_cast<int>(bn::macroSource(k)); }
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
    float effective(ParamId id) { return played(static_cast<int>(id)); }
};

} // namespace bn::ui
