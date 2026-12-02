// SPDX-License-Identifier: AGPL-3.0-or-later
// Everything the interface knows about the outside world. The plugin implements it over JUCE; the off-screen harness
// implements it with the real engine playing. On top of Pole Field's own typed interface it is the studio kit's
// model (hba/kit/model.h), implemented once by forwarding (ui/src/kit_model.cpp).
#pragma once

#include <hba/kit/model.h>
#include <hba/ui/accessible_controls.h>

#include "pf/cubes.h"
#include "pf/modulation.h"
#include "pf/modulators.h"
#include "pf/params.h"
#include "pf/telemetry.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace pf::ui {

using PresetInfo = hba::kit::PresetInfo;

// What the editor reads once a frame: the engine's report, and the meter and spectra the plugin measures from the
// audio it passed (sample peaks with the shared ballistics; the spectra Hann-windowed 4096-point FFTs in dBFS, a
// full-scale sine reading 0 dB).
struct Visuals {
    static constexpr int kSpectrumBands = 160;
    static constexpr int kEnvHistoryPoints = 96;

    TelemetrySnapshot engine{};
    std::array<float, kSpectrumBands> spectrumDb{};      // the output
    std::array<float, kSpectrumBands> inputSpectrumDb{}; // the input, before the filterbank
    std::array<float, kEnvHistoryPoints> envHistory{};   // the follower, newest last, one point a frame
    float peakDbLeft = -100.0f;
    float peakDbRight = -100.0f;
    float inPeakDbLeft = -100.0f;
    float inPeakDbRight = -100.0f;
    float gainReductionDb = 0.0f;
    int latencySamples = 0;
};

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

    // ---- Pole Field's typed interface (the plugin and the harness implement this) ------------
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

    // The Imprint Cube's four front corners (A..D), each imprinted from audio: a file (browsed or dropped), or the
    // last 0.7 s of what came in. Each is one undo step and switches the cube to the Imprint Cube.
    virtual ImprintData imprint() const = 0;
    virtual std::string imprintSlotLabel(int slot) const = 0;
    virtual void browseImprintAudioSlot(int /*slot*/) {}
    // False when nothing has come in to imprint from.
    virtual bool captureLiveImprint(int /*slot*/) { return false; }
    virtual void clearImprintSlot(int slot) = 0;

    // What the engine and the plugin reported, read once a frame (refreshVisuals).
    virtual const Visuals& visuals() const = 0;
    // The rate the engine runs at (the filterbank runs at it times the oversampling), so a picture of a filter draws
    // the digital filter that plays.
    double sampleRate() const { return static_cast<double>(std::max(8000.0f, visuals().engine.sampleRate)); }
    int oversampling() const { return std::max(1, visuals().engine.oversampling); }

    // A library fingerprint for preset `index`: a key for its content, and a job (run on a worker thread) that
    // renders the preset through the engine and measures it. False when it cannot be measured.
    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    // Every parameter as the engine plays it: while something plays through it, what it reports (the routes
    // applied); at rest, restParams(). Every picture draws from these.
    Params playedParams() const;
    // At rest: the values the routes play with nothing coming in (no audio, no MIDI: the modulators, the follower
    // and the expression at 0, the macros where they are set). Where a handle's ring sits, and what it stores
    // through. Worked out again when a value or a route changes, or a new frame's report arrives.
    const Params& restParams() const;
    // Every value as stored.
    Params setValues() const;
    // The value to store for `id` so that it plays `target` at rest, through the routes: the nearest it can reach
    // when the target is out of reach.
    float throughRoutes(ParamId id, double target) const;

    // ---- The studio kit's interface, forwarded to the typed one above (kit_model.cpp) -------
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
    bool sounding() const final { return visuals().engine.active; }
    int macroCount() const final { return kMacroCount; }
    int macroParam(int k) const final { return static_cast<int>(pf::macroParam(k)); }
    int macroSource(int k) const final { return static_cast<int>(pf::macroSource(k)); }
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
    // Changes whenever an Imprint corner is imprinted, replaced or cleared (each enabled corner's sections).
    std::uint64_t imprintKey() const;
    float effective(ParamId id) { return played(static_cast<int>(id)); }

  protected:
    // A new frame: what the routes play at rest is worked out again when next asked.
    void invalidateRest() const { restValid_ = false; }

  private:
    ModRoutes routesNow() const;
    mutable Params rest_ = Params::defaults();
    mutable Params restSet_ = Params::defaults();
    mutable ModRoutes restRoutes_{};
    mutable ModSourceValues restHeld_{};
    mutable std::uint64_t restHash_ = 0;
    mutable bool restValid_ = false;
};

} // namespace pf::ui
