// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Everything the Varactor UI reads and writes across the plugin boundary (JUCE host or off-screen harness).
#pragma once

#include "vr/dsp_law.h"
#include "vr/modulation.h"
#include "vr/param_help.h"
#include "vr/params.h"
#include "vr/sequencer.h"
#include "vr/telemetry.h"

#include <hba/kit/typed_model.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace vr::ui {

using PresetInfo = hba::kit::PresetInfo;

enum class BounceState : std::uint8_t { idle, rendering, ready, failed };

struct Kit {
    using Matrix = vr::Matrix;
    using Params = vr::Params;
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

    // 32-step polymetric sequencer pattern access + undo gesture brackets.
    virtual SeqPattern sequence() const = 0;
    virtual std::uint64_t sequenceRevision() const { return 0; }
    virtual void setSequence(const SeqPattern& seq) = 0;
    virtual void beginSeqEdit() { beginMatrixEdit(); }
    virtual void endSeqEdit() { endMatrixEdit(); }

    // Real-time audio-thread telemetry snapshot (read on UI thread).
    virtual const TelemetrySnapshot& visuals() const = 0;

    // Interactive stage controls: manual CdS Vactrol PING, Touch Play, WAV bounce & MIDI drag-out.
    virtual void triggerPing(float /*strength*/ = 1.0f) {}
    virtual void setTouchPlay(bool /*active*/, int /*midiNote*/, int /*chordMode*/ = 0) {}
    virtual BounceState bounceState() const { return BounceState::idle; }
    virtual void prepareWavBounce(bool /*force*/ = false) {}
    virtual void startWavDrag() {}
    // The MIDI chip's press writes the sequence's file as the sound is then; the drag starts once it is ready.
    virtual void prepareMidi() {}
    virtual bool midiReady() const { return false; }
    virtual void startMidiDrag() {}

    // Exact analytical frequency responses matching vr/dsp_law.h.
    double sampleRate() const { return std::max(8000.0, static_cast<double>(visuals().sampleRate)); }
    int oversampling() const { return std::max(1, visuals().oversampling); }
    double engineRate() const { return sampleRate() * static_cast<double>(oversampling()); }

    double probeAcidDb(const Params& p, double hz) const;
    double probeLpgDb(const Params& p, double hz) const;
    double probeCombinedDb(const Params& p, double hz) const;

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
    ModSourceValues sourcesAtRest(const Params& set) const;
};

} // namespace vr::ui
