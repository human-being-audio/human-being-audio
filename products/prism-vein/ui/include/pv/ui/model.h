// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Everything the interface knows about the outside world. The plugin implements it over JUCE; the off-screen
// harness implements it with the real engine playing. It is the studio kit's model over Prism Vein's tables
// (hba/kit/typed_model.h).
#pragma once

#include <hba/kit/typed_model.h>

#include "pv/chords.h"
#include "pv/modulation.h"
#include "pv/modulators.h"
#include "pv/param_help.h"
#include "pv/params.h"
#include "pv/telemetry.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace pv::ui {

using PresetEntry = hba::kit::PresetInfo;

// What the studio kit reads of Prism Vein beyond its tables (hba/kit/typed_model.h).
struct Kit {
    using Matrix = pv::Matrix;
    using Params = pv::Params;
    struct Motion {
        static constexpr int count = kModCount;
        static constexpr auto& rates = kModRateQuarters;
        using Field = ModField;
    };
    static constexpr auto& help = kParamHelp;
    static constexpr int macros = kMacroCount;
    static void engrave(const hba::kit::Engrave<ParamId>& engrave);
    static Params rest(const Params& set, const ModRoutes& routes, const ModSourceValues& sources);
};

class Model : public hba::kit::TypedModel<Model, Kit> {
  public:
    ~Model() override = default;

    virtual hba::dsp::Curve modCurve(int mod) const = 0;
    virtual void setModCurve(int mod, const hba::dsp::Curve& curve) = 0;

    // The four chords. Each change is one undo step (one that changes nothing leaves none).
    virtual Chords chords() const = 0;
    virtual void setChord(int slot, const Chord& chord) = 0;
    // The chord the held MIDI notes make, into a slot (one undo step); false when none are held.
    virtual bool captureHeldChord(int /*slot*/) { return false; }

    // What the engine reported, read once a frame (refreshVisuals).
    virtual const TelemetrySnapshot& visuals() const = 0;
    double sampleRate() const { return static_cast<double>(std::max(8000.0f, visuals().sampleRate)); }

    // A library fingerprint for preset `index`: a key for its content and a job (run on a worker thread) that
    // renders the preset through the engine and measures it.
    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    // The chord's voices as the engine plays them (from the telemetry while it sounds; else the slot the editor
    // shows, voiced and tuned as the engine would).
    Voices playedVoices() const;

    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;
    bool sounding() const final { return visuals().sounding; }
    // Changes with the values the routes play at rest, the chords and the voices the engine plays.
    float wiredKey() const final;

    float reportedSource(int s) const { return visuals().source[static_cast<std::size_t>(s)]; }
    float reportedPlayed(ParamId id) const { return visuals().played[static_cast<std::size_t>(id)]; }
    hba::kit::LaneReport reportedLane(int m) const;
    // The macros where they are set and the key at the chord's root; every other source at 0.
    ModSourceValues sourcesAtRest(const Params& set) const { return restingSources(set, visuals().rootNote); }
};

} // namespace pv::ui
