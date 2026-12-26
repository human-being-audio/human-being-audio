// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Everything the HBAG96 UI reads and writes across the plugin boundary (JUCE host or off-screen harness).
#pragma once

#include "ts/modulation.h"
#include "ts/param_help.h"
#include "ts/params.h"
#include "ts/telemetry.h"
#include "ts/terrain.h"

#include <hba/kit/typed_model.h>

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace ts::ui {

using PresetInfo = hba::kit::PresetInfo;

enum class BounceState : std::uint8_t { idle, rendering, ready, failed };

// What the studio kit reads of HBAG96 beyond its tables (hba/kit/typed_model.h).
struct Kit {
    using Matrix = ts::Matrix;
    using Params = ts::Params;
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

    // Real-time audio-thread snapshot & active 2D Voronoi terrain (read on UI thread).
    virtual const TelemetrySnapshot& visuals() const = 0;
    virtual const Terrain& activeTerrain() const = 0;
    virtual std::uint64_t terrainGeneration() const = 0;
    virtual std::string userSampleName() const { return {}; }
    virtual bool hasUserSample() const { return false; }

    // Mouse-playable Voronoi Touch & Hold Chord audition, sample drop/load, and stereo WAV drag-out.
    virtual void setTouchPlay(bool /*active*/, float /*x*/, float /*y*/, int /*midiNote*/, int /*chordMode*/ = 0) {}
    virtual void openSampleBrowser() {}
    virtual void clearUserSample() {}
    virtual bool isDraggingFileOver() const { return false; }
    virtual BounceState bounceState() const { return BounceState::idle; }
    virtual void prepareWavBounce(bool /*force*/ = false) {}
    virtual void startWavDrag() {}

    // As playedParams(), with the cutoff where the newest voice's key tracking, envelope and pressure have it.
    Params playedFilter() const;
    // What the filter plays at these settings, in dB, at points evenly spaced on a log axis from lowHz to highHz.
    void filterCurve(const Params& p, float lowHz, float highHz, std::span<float> db) const;
    double sampleRate() const { return std::max(8000.0, static_cast<double>(visuals().sampleRate)); }
    int oversampling() const { return std::max(1, visuals().oversampling); }
    double filterRate() const { return sampleRate() * static_cast<double>(oversampling()); }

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

} // namespace ts::ui
