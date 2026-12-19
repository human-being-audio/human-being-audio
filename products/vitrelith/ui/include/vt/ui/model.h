// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Everything the Vitrelith UI reads and writes across the plugin boundary (JUCE host or off-screen harness).
#pragma once

#include "vt/formant_law.h"
#include "vt/modulation.h"
#include "vt/param_help.h"
#include "vt/params.h"
#include "vt/resonator_law.h"
#include "vt/telemetry.h"

#include <hba/kit/typed_model.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace vt::ui {

using PresetInfo = hba::kit::PresetInfo;

enum class BounceState : std::uint8_t { idle, rendering, ready, failed };

// What the studio kit reads of Vitrelith beyond its tables (hba/kit/typed_model.h).
struct Kit {
    using Matrix = vt::Matrix;
    using Params = vt::Params;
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

    // 4-lane Free EG gesture curves (editable on Morph & Gestures page or recorded live on 3D Chamber).
    virtual hba::dsp::Curve freeCurve(int lane) const = 0;
    virtual void setFreeCurve(int lane, const hba::dsp::Curve& curve) = 0;
    virtual void beginFreeEdit() { beginMatrixEdit(); }
    virtual void endFreeEdit() { endMatrixEdit(); }

    // Real-time audio-thread telemetry snapshot (read on UI thread).
    virtual const TelemetrySnapshot& visuals() const = 0;

    // Mouse-playable chord audition and stereo WAV drag-out.
    virtual void setTouchPlay(bool /*active*/, int /*midiNote*/, int /*chordMode*/ = 0) {}
    virtual BounceState bounceState() const { return BounceState::idle; }
    virtual void prepareWavBounce(bool /*force*/ = false) {}
    virtual void startWavDrag() {}

    // Exact analytical frequency responses matching vt/formant_law.h and vt/resonator_law.h.
    double sampleRate() const { return std::max(8000.0, static_cast<double>(visuals().sampleRate)); }
    int oversampling() const { return std::max(1, visuals().oversampling); }
    double engineRate() const { return sampleRate() * static_cast<double>(oversampling()); }

    double probeFormantDb(const Params& p, double hz) const;
    double probeFilterDb(const Params& p, double hz) const;
    double probeCombinedPostDb(const Params& p, double hz) const;
    double probeModalDb(const Params& p, double hz) const;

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
    // The macros and Morph where they are set, the MIDI sources where the engine holds them.
    ModSourceValues sourcesAtRest(const Params& set) const;
};

} // namespace vt::ui
