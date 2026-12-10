// SPDX-License-Identifier: AGPL-3.0-or-later
// Everything the Vernier UI reads and writes across the plugin boundary (JUCE host or off-screen harness).
#pragma once

#include "vn/dac_law.h"
#include "vn/modulation.h"
#include "vn/params.h"
#include "vn/sample.h"
#include "vn/telemetry.h"
#include "vn/zplane_law.h"

#include <hba/kit/model.h>
#include <hba/ui/accessible_controls.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace vn::ui {

using PresetInfo = hba::kit::PresetInfo;

enum class BounceState : std::uint8_t { idle, rendering, ready, failed };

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
    virtual hba::dsp::Curve modCurve(int mod) const = 0;
    virtual void setModCurve(int mod, const hba::dsp::Curve& curve) = 0;

    // Real-time audio-thread telemetry snapshot (read on UI thread).
    virtual const TelemetrySnapshot& visuals() const = 0;

    // Mouse-playable chord audition and stereo WAV drag-out.
    virtual void setTouchPlay(bool /*active*/, int /*midiNote*/, int /*chordMode*/ = 0) {}
    virtual BounceState bounceState() const { return BounceState::idle; }
    virtual void prepareWavBounce(bool /*force*/ = false) {}
    virtual void startWavDrag() {}

    // The player's own sample: what the editor loads, and what it reads back. The plugin opens the system's file
    // chooser and decodes off the message thread; the off-screen harness has none.
    virtual const SampleData* userSample() const { return nullptr; }
    virtual void chooseSample() {}
    virtual bool loadSampleFile(const std::string& /*path*/) { return false; }
    // Whether a file is being dragged over the editor (the plug-in's editor takes the drop).
    virtual bool sampleDropHover() const { return false; }
    // What the last load did, in a few words ("break.wav  ·  174.6 Hz  ·  8 slices", or why it failed).
    virtual std::string sampleNote() const { return {}; }
    // Whether Vernier reads a file of this name (by its extension).
    static bool readsAudioFile(std::string_view path);

    // The source `index` (the vault's, or the player's own as the last), null while the player has loaded none.
    const SampleData* sourceData(int index) const;

    // The rate the voices run at, and the z-plane filter, output filter and preamp as the engine plays them
    // (vn/zplane_law.h, vn/dac_law.h: the pictures and the engine read one law).
    double sampleRate() const { return std::max(8000.0, static_cast<double>(visuals().sampleRate)); }
    int oversampling() const { return std::max(1, visuals().oversampling); }
    double filterRate() const;
    zplane::Setting zSetting(const Params& p, bool played) const;
    double probeZPlaneDb(const Params& p, double hz, bool played) const;
    double probeReconDb(const Params& p, double hz) const;

    // Library acoustic fingerprint job (run on background worker by kit::Library).
    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    Params playedParams() const;
    const Params& restParams() const;
    Params setValues() const;
    float throughRoutes(ParamId id, double target) const;

    // hba::kit::Model implementation (forwarded cleanly once in kit_model.cpp).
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
    int sourceCount() const final { return static_cast<int>(kModSourceCount); }
    hba::kit::SourceInfo source(int s) const final;
    bool sourceLevel(int s, float& value) const final;
    float reach(int param) const final;
    std::optional<float> moved(int param, float base, float sum) const final;
    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;
    int routeSlots() const final { return kModSlotCount; }
    bool routesVia() const final { return true; }
    hba::kit::Route route(int slot) const final;
    void setRoute(int slot, const hba::kit::Route& route) final;
    bool sounding() const final { return visuals().active; }
    int macroCount() const final { return kMacroCount; }
    int macroParam(int k) const final { return static_cast<int>(vn::macroParam(k)); }
    int macroSource(int k) const final { return static_cast<int>(vn::macroSource(k)); }
    int curveCount() const final { return kModCount; }
    std::string curveName(int index) const final { return std::string(modSourceInfo(modulatorSource(index)).name); }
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
    bool reportsPlayed(int id) const final { return Matrix::destFor(static_cast<ParamId>(id)).has_value(); }
    float played(int id) final;
    float wiredKey() const final;
    float effective(ParamId id) { return played(static_cast<int>(id)); }

  protected:
    void invalidateRest() const { restValid_ = false; }

  private:
    ModRoutes routesNow() const;

    mutable bool restValid_ = false;
    mutable Params restSet_{};
    mutable ModRoutes restRoutes_{};
    mutable ModSourceValues restHeld_{};
    mutable Params rest_{};
    mutable float restKey_ = 0.0f;
};

} // namespace vn::ui
