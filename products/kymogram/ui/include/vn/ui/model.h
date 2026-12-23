// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Everything the Kymogram UI reads and writes across the plugin boundary (JUCE host or off-screen harness).
#pragma once

#include "vn/dac_law.h"
#include "vn/modulation.h"
#include "vn/param_help.h"
#include "vn/params.h"
#include "vn/sample.h"
#include "vn/telemetry.h"
#include "vn/zplane_law.h"

#include <hba/kit/typed_model.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace vn::ui {

using PresetInfo = hba::kit::PresetInfo;

enum class BounceState : std::uint8_t { idle, rendering, ready, failed };

// What the studio kit reads of Kymogram beyond its tables (hba/kit/typed_model.h).
struct Kit {
    using Matrix = vn::Matrix;
    using Params = vn::Params;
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

    // Real-time audio-thread telemetry snapshot (read on UI thread).
    virtual const TelemetrySnapshot& visuals() const = 0;

    // Mouse-playable chord audition and stereo WAV drag-out.
    virtual void setTouchPlay(bool /*active*/, int /*midiNote*/, int /*chordMode*/ = 0) {}
    virtual BounceState bounceState() const { return BounceState::idle; }
    virtual void prepareWavBounce(bool /*force*/ = false) {}
    virtual void startWavDrag() {}

    // The player's own sample: what the editor loads, and what it reads back. The plugin opens the system's file
    // chooser and decodes off the message thread; the off-screen harness has none.
    virtual const std::shared_ptr<const SampleData>& userSource() const {
        static const std::shared_ptr<const SampleData> empty;
        return empty;
    }
    const SampleData* userSample() const { return userSource().get(); }
    virtual void chooseSample() {}
    virtual bool loadSampleFile(const std::string& /*path*/) { return false; }
    // The proposed source file while the plug-in's editor is accepting a drag.
    virtual std::string_view sampleDropName() const { return {}; }
    // What the last load did, in a few words ("break.wav  ·  174.6 Hz  ·  8 slices", or why it failed).
    virtual std::string sampleNote() const { return {}; }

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

    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;
    bool sounding() const final { return visuals().active; }
    // LFO 1-4 and Func 1-2, as the sources name them.
    std::string curveName(int index) const final { return std::string(modSourceInfo(modulatorSource(index)).name); }

    float reportedSource(int s) const { return visuals().source[static_cast<std::size_t>(s)]; }
    float reportedPlayed(ParamId id) const { return visuals().modulated[id]; }
    hba::kit::LaneReport reportedLane(int m) const;
    // The macros where they are set, the MIDI sources where the engine holds them.
    ModSourceValues sourcesAtRest(const Params& set) const;
};

} // namespace vn::ui
