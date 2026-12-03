// Everything the interface knows about the outside world. The plugin implements it over JUCE; the
// off-screen harness implements it with canned data. On top of Tract Form's own typed interface it is
// the studio kit's model (hba/kit/model.h), implemented once here by forwarding (ui/src/kit_model.cpp).
#pragma once

#include <hba/kit/model.h>
#include <hba/ui/accessible_controls.h>

#include "tf/modulation.h"
#include "tf/modulators.h"
#include "tf/params.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace tf::ui {

// Display-ready data, refreshed by the model once per frame.
struct Visuals {
    static constexpr int kScopePoints = 512;
    static constexpr int kGonioPoints = 256;
    static constexpr int kSpectrumBands = 160;

    // Two periods of the master sine (the lock), the sub and the growl as they are summed into the
    // output (before the amp gate), and the output, phase-locked to the master. -1..1.
    std::array<float, kScopePoints> scopeMaster{};
    std::array<float, kScopePoints> scopeSub{};
    std::array<float, kScopePoints> scopeGrowl{};
    std::array<float, kScopePoints> scopeOut{};

    // Recent output sample pairs for the phase scope. -1..1.
    std::array<float, kGonioPoints> gonioLeft{};
    std::array<float, kGonioPoints> gonioRight{};
    float correlation = 0.0f;

    // Output spectrum in dBFS, log-spaced from 20 Hz to 20 kHz.
    std::array<float, kSpectrumBands> spectrumDb{};

    float peakDbLeft = -100.0f;
    float peakDbRight = -100.0f;
    float gainReductionDb = 0.0f; // the limiters', now
    float growlClipDb = 0.0f;     // the growl clipper's, mean over the last block
    float squashMakeupDb = 0.0f;  // Squash's make-up gain now

    // What the modulation is doing: each modulator's send and phase, every source, every route's
    // contribution, and every parameter as played.
    ModulationState mod{};

    float hz = 0.0f;
    int note = -1; // MIDI note, -1 when silent
    bool gate = false;

    // Where the engine runs: the host's tempo and sample rate, and Quality's oversampling factor.
    double bpm = 174.0;
    double sampleRate = 48000.0;
    int oversampling = 4;
};

enum class ResampleState { idle, rendering, ready, failed };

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

    // ---- Tract Form's typed interface (the plugin and the harness implement this) ----------
    virtual float get(ParamId id) const = 0;
    virtual void begin(ParamId id) = 0;
    virtual void beginNudge(ParamId id) { begin(id); }
    virtual void beginJoined(ParamId id) { begin(id); }
    virtual void beginPair(ParamId a, ParamId b) {
        begin(a);
        begin(b);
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

    virtual const Visuals& visuals() = 0;
    // The parameter values a preset would load. False if unavailable.
    virtual bool presetParams(int /*index*/, Params& /*out*/) const { return false; }
    // A library fingerprint for preset `index`: a key for its content, and a job (run on a worker thread)
    // that renders it through the engine and measures it. False when it cannot be measured.
    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    virtual ResampleState resampleState() const { return ResampleState::idle; }
    virtual void resample() {}
    // Starts a drag of the rendered file into the host, from a mouse drag once a render is ready.
    virtual void dragResampledFile() {}
    // Press-and-hold audition note from the interface.
    virtual void setAudition(bool /*down*/) {}

    // ---- The studio kit's interface, forwarded to the typed one above ----------------------
    int paramCount() const final { return kParamCount; }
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
    int macroParam(int k) const final { return static_cast<int>(tf::macroParam(k)); }
    int macroSource(int k) const final { return static_cast<int>(tf::macroSource(k)); }
    int curveCount() const final { return kModCount; }
    std::string curveName(int index) const final { return "Mod " + std::to_string(index + 1); }
    // A modulator that follows another plays its leader's shape: its page draws and edits that one.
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
    // Where a parameter is being played right now (routes applied), for the live marks on controls.
    float effective(ParamId id) { return played(static_cast<int>(id)); }
};

} // namespace tf::ui
