// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Everything the Hatflux UI reads and writes across the plugin boundary (JUCE host or off-screen harness).
#pragma once

#include "ss/dsp_law.h"
#include "ss/groove.h"
#include "ss/modulation.h"
#include "ss/param_help.h"
#include "ss/params.h"
#include "ss/telemetry.h"

#include <hba/kit/typed_model.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ss::ui {

using PresetInfo = hba::kit::PresetInfo;

enum class BounceState : std::uint8_t { idle, rendering, ready, failed };

struct Kit {
    using Matrix = ss::Matrix;
    using Params = ss::Params;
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

    // 4-lane 32-step polymetric micro-groove pattern access + undo gesture brackets + Sequence Hold across presets.
    virtual GroovePattern groove() const = 0;
    virtual std::uint64_t grooveRevision() const { return 0; }
    virtual void setGroove(const GroovePattern& pattern) = 0;
    virtual void beginGrooveEdit() { beginMatrixEdit(); }
    virtual void endGrooveEdit() { endMatrixEdit(); }
    virtual bool grooveLocked() const { return false; }
    virtual void setGrooveLocked(bool /*locked*/) {}

    // Real-time audio-thread telemetry snapshot (read on UI thread).
    virtual const Telemetry& visuals() const = 0;

    // Interactive stage actions: manual hit audition, pedal chick, Touch Play surface drag, WAV/MIDI drag-out.
    virtual void triggerHit(int /*lane*/ = 0, float /*velocity*/ = 0.90f, float /*openOverride*/ = -1.0f) {}
    virtual void triggerPedalChick(float /*velocity*/ = 0.88f) {}
    virtual void setTouchPlay(bool /*active*/, float /*strikePos*/ = 0.58f, float /*clutchOpen*/ = 0.18f) {}
    virtual BounceState bounceState() const { return BounceState::idle; }
    virtual void prepareWavBounce(bool /*force*/ = false) {}
    virtual void startWavDrag() {}
    virtual void startMidiDrag() {}

    // Exact analytical frequency responses matching ss/dsp_law.h.
    double sampleRate() const { return std::max(8000.0, static_cast<double>(visuals().sampleRate)); }
    int oversampling() const {
        const int q = std::clamp(static_cast<int>(std::lround(get(ParamId::quality))), 0, 2);
        return kQualityFactors[static_cast<std::size_t>(q)];
    }
    double engineRate() const { return sampleRate() * static_cast<double>(oversampling()); }

    // Where the metal's band-pass sits and what its six oscillators are tuned from: the newest hit's, or while
    // nothing sounds, as set.
    double metalBandHz(const Params& p) const;
    double metalBaseHz(const Params& p) const;
    double probeMetalBpDb(const Params& p, double hz) const;
    double probeMasterToneDb(const Params& p, double hz) const;

    // The hit ringing on the plate, or while none does, the one the next would make.
    law::PlateHit plateHit(const Params& p) const;

    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;
    bool sounding() const final { return visuals().activeVoices > 0; }

    float reportedSource(int s) const;
    float reportedPlayed(ParamId id) const { return visuals().played[static_cast<std::size_t>(id)]; }
    hba::kit::LaneReport reportedLane(int m) const;
    ModSourceValues sourcesAtRest(const Params& set) const;
};

} // namespace ss::ui
