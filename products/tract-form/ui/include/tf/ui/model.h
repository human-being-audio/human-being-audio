// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Everything the Tract Form UI reads and writes across the plugin boundary (JUCE host or off-screen harness).
#pragma once

#include "tf/filter_law.h"
#include "tf/fseq.h"
#include "tf/modulation.h"
#include "tf/param_help.h"
#include "tf/params.h"
#include "tf/telemetry.h"

#include <hba/kit/typed_model.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace tf::ui {

using PresetInfo = hba::kit::PresetInfo;

struct Audition {
    int note = 41;
    int chord = 0;
    int bars = 1;
    bool operator==(const Audition&) const = default;
};

enum class BounceState : std::uint8_t { idle, rendering, ready, failed, needsCapture };

// What the studio kit reads of Tract Form beyond its tables (hba/kit/typed_model.h).
struct Kit {
    using Matrix = tf::Matrix;
    using Params = tf::Params;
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

    virtual Fseq sequence() const = 0;
    virtual void setSequence(const Fseq& value) = 0;
    bool routesToFollow(int slot) const {
        const auto route = modRoute(slot);
        return route.active() && route.dest == Matrix::destFor(ParamId::follow);
    }
    bool followRouted() const {
        for (int slot = 0; slot < kModSlotCount; ++slot)
            if (routesToFollow(slot))
                return true;
        return false;
    }
    bool commitCapture() {
        const auto& take = visuals().capture;
        if (!visuals().sidechain || !take.ready() || !take.audible())
            return false;
        beginPair(ParamId::sequence, ParamId::follow);
        setSequence(take.curves());
        for (int slot = 0; slot < kModSlotCount; ++slot)
            if (routesToFollow(slot))
                setModRoute(slot, {});
        set(ParamId::sequence, 1.f);
        set(ParamId::follow, 0.f);
        endPair(ParamId::sequence, ParamId::follow);
        return true;
    }
    virtual hba::dsp::Curve modCurve(int mod) const = 0;
    virtual void setModCurve(int mod, const hba::dsp::Curve& curve) = 0;

    // Real-time audio-thread telemetry snapshot (read on UI thread).
    virtual const TelemetrySnapshot& visuals() const = 0;

    // Mouse-playable chord audition and stereo WAV drag-out.
    virtual void setTouchPlay(bool /*active*/, int /*midiNote*/, int /*chordMode*/ = 0) {}
    virtual void selectAudition(Audition) = 0;
    virtual BounceState bounceState() const { return BounceState::idle; }
    virtual void prepareWavBounce(bool /*force*/ = false) {}
    virtual void startWavDrag() {}

    // Exact analytical filter frequency responses matching tf/filter_law.h.
    double sampleRate() const { return std::max(8000.0, static_cast<double>(visuals().sampleRate)); }
    int oversampling() const { return std::max(1, visuals().oversampling); }
    double filterRate() const { return sampleRate() * static_cast<double>(oversampling()); }

    double probeFilter1Db(const Params& p, double hz) const;
    double probeFilter2Db(const Params& p, double hz) const;
    double probeDualFilterDb(const Params& p, double hz) const;

    // Library acoustic fingerprint job (run on background worker by kit::Library).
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
    // The macros where they are set, the MIDI sources where the engine holds them.
    ModSourceValues sourcesAtRest(const Params& set) const;
};

} // namespace tf::ui
