// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Everything the interface knows about the outside world. The plugin implements it over JUCE; the off-screen harness
// implements it with the real engine playing. It is the studio kit's model over Stage's tables (hba/kit/typed_model.h).
#pragma once

#include <hba/kit/typed_model.h>

#include "st/modulation.h"
#include "st/modulators.h"
#include "st/param_help.h"
#include "st/params.h"
#include "st/telemetry.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace st::ui {

using PresetInfo = hba::kit::PresetInfo;

// The heard sources, in the order the pictures show them.
inline constexpr std::array<ModSource, 8> kHeardSources{ModSource::level, ModSource::low,   ModSource::mid,
                                                        ModSource::high,  ModSource::onset, ModSource::bright,
                                                        ModSource::noise, ModSource::pitch};

// What a track can play, in ScreenLink's order: the drums, then the layers.
inline constexpr std::array<const char*, 5> kRoles{"Drums", "Layer 1", "Layer 2", "Layer 3", "Layer 4"};

// What the editor reads once a frame: the engine's report, the last few seconds of it, and the input's meter.
struct Visuals {
    static constexpr std::size_t kHistory = 240; // one point a frame: four seconds at 60 a second

    TelemetrySnapshot engine{};
    using Lanes = std::array<std::array<float, kHistory>, 8>;
    Lanes knobs{}; // the scene's controls as played, newest last
    Lanes heard{}; // kHeardSources, 0..1 (Pitch from its lowest octave to its highest)
    float inPeakDbLeft = -100.0f;
    float inPeakDbRight = -100.0f;
    bool connected = false; // to the Stage Screen
    bool started = false;   // something has played since the editor opened

    // Takes a frame's report. The lanes move only while something plays, so an idle editor has nothing to redraw.
    void take(const TelemetrySnapshot& report, float seconds);
};

// What the studio kit reads of Stage beyond its tables (hba/kit/typed_model.h).
struct Kit {
    using Matrix = st::Matrix;
    using Params = st::Params;
    using Motion = st::Motion;
    static constexpr auto& help = kParamHelp;
    static constexpr int macros = kMacroCount;
    static constexpr bool via = true;
    static void engrave(const hba::kit::Engrave<ParamId>& engrave);
    static Params rest(const Params& set, const ModRoutes& routes, const ModSourceValues& sources);
};

class Model : public hba::kit::TypedModel<Model, Kit> {
  public:
    ~Model() override = default;

    // The Motion modulators' drawn curves (beginCurveEdit, then set as the hand moves).
    virtual hba::dsp::Curve modCurve(int mod) const = 0;
    virtual void setModCurve(int mod, const hba::dsp::Curve& curve) = 0;

    virtual const Visuals& visuals() const = 0;

    // What this track plays: an index into kRoles. The session's, outside presets and undo.
    virtual int trackRole() const = 0;
    virtual void setTrackRole(int role) = 0;
    // Brings the Stage Screen up. False where there is no way to (then the page says how).
    virtual bool canOpenScreen() const { return false; }
    virtual void openScreen() {}

    // A library fingerprint for preset `index`: a key for its content, and a job (run on a worker thread) that
    // plays the preset and measures it. False when it cannot be measured.
    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;
    bool sounding() const final { return visuals().engine.active; }

    float reportedSource(int s) const { return visuals().engine.source[static_cast<std::size_t>(s)]; }
    float reportedPlayed(ParamId id) const { return visuals().engine.played[static_cast<std::size_t>(id)]; }
    hba::kit::LaneReport reportedLane(int m) const;
    // The modulators and the ear at rest, the held sources where the engine holds them.
    ModSourceValues sourcesAtRest(const Params& set) const;
};

} // namespace st::ui
