// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Everything the Isotidal UI reads and writes across the plugin boundary (JUCE host or off-screen harness).
#pragma once

#include "so/image.h"
#include "so/modulation.h"
#include "so/param_help.h"
#include "so/params.h"
#include "so/telemetry.h"

#include <hba/kit/typed_model.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace so::ui {

using PresetInfo = hba::kit::PresetInfo;

struct Audition {
    int note = 41;
    int chord = 0;
    int bars = 1;
    bool operator==(const Audition&) const = default;
};

enum class BounceState : std::uint8_t { idle, rendering, ready, failed };

// What the studio kit reads of Isotidal beyond its tables (hba/kit/typed_model.h).
struct Kit {
    using Matrix = so::Matrix;
    using Params = so::Params;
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
    virtual void selectAudition(Audition) = 0;
    virtual BounceState bounceState() const { return BounceState::idle; }
    virtual void prepareWavBounce(bool /*force*/ = false) {}
    virtual void startWavDrag() {}

    double sampleRate() const { return std::max(8000.0, static_cast<double>(visuals().sampleRate)); }
    virtual ImagePtr image() const = 0;
    virtual void chooseImage() = 0;
    virtual void clearImage() = 0;
    virtual std::string importStatus() const = 0;
    virtual bool dropping() const = 0;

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

} // namespace so::ui
