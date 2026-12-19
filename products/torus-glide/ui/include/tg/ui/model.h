// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Everything the interface knows about the outside world. The plugin implements it over JUCE; the off-screen
// harness implements it with the real engine playing. It is the studio kit's model over Torus Glide's tables
// (hba/kit/typed_model.h).
#pragma once

#include <hba/kit/typed_model.h>

#include "tg/chord_matrix.h"
#include "tg/modulation.h"
#include "tg/modulators.h"
#include "tg/param_help.h"
#include "tg/params.h"
#include "tg/telemetry.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace tg::ui {

enum class ResampleState { idle, rendering, ready, failed };
using PresetEntry = hba::kit::PresetInfo;

// What the studio kit reads of Torus Glide beyond its tables (hba/kit/typed_model.h).
struct Kit {
    using Matrix = tg::Matrix;
    using Params = tg::Params;
    struct Motion {
        static constexpr int count = kModCount;
        static constexpr auto& rates = kModRateQuarters;
        using Field = ModField;
    };
    static constexpr auto& help = kParamHelp;
    static constexpr int macros = kMacroCount;
    static void engrave(const hba::kit::Engrave<ParamId>& engrave);
    // The next note as the routes will start it, in the engine's order: the routes, the pad's world while the pad
    // plays, the ranges, Möbius' morph.
    static Params rest(const Params& set, const ModRoutes& routes, const ModSourceValues& sources);
};

class Model : public hba::kit::TypedModel<Model, Kit> {
  public:
    ~Model() override = default;

    virtual hba::dsp::Curve modCurve(int mod) const = 0;
    virtual void setModCurve(int mod, const hba::dsp::Curve& curve) = 0;

    // The four Copedent chords (scenes A..D, five voices each). A node dragged is one undo step: begin, set as the
    // hand moves, end (an edit that changed nothing leaves no step).
    virtual SceneMatrix sceneMatrix() const = 0;
    virtual void beginSceneEdit() {}
    virtual void setSceneMatrix(const SceneMatrix& next) = 0;
    virtual void endSceneEdit() {}
    // Each one undo step: voice-leads the scenes, puts the voicing pack's chords back, captures the held notes
    // into a scene (false when none are held), and slides the morph to a scene.
    virtual void optimizeVoiceLeading() = 0;
    virtual void resetSceneMatrix() = 0;
    virtual bool captureHeldChord(int sceneIndex) = 0;
    virtual void jumpToScene(int sceneIndex) = 0;

    // What the engine reported, read once a frame (refreshVisuals).
    virtual const TelemetrySnapshot& visuals() const = 0;
    // The rate the engine runs at (its filters and crossover run there), so a picture of a filter draws the
    // digital filter that plays.
    double sampleRate() const { return static_cast<double>(std::max(8000.0f, visuals().sampleRate)); }
    // The root the manifold is built on as it plays: the key held with glide and bend, or with none the drone's
    // (C2 + Root Key), as the engine reports it.
    double rootMidi() const { return static_cast<double>(visuals().rootMidi); }

    // The note readout: the engine plays while it is held (lock-free, message thread).
    virtual void setAudition(bool /*active*/) {}

    // The loop as a file (rendered off the audio thread, dragged into the host) and as MPE MIDI.
    virtual ResampleState resampleState() const { return ResampleState::idle; }
    virtual void startResample() {}
    virtual void dragResampledWav() {}
    virtual void dragExportedMidi() {}

    // A library fingerprint for preset `index`: a key for its content, and a job (run on a worker thread) that
    // renders the preset through the engine and measures it. False when it cannot be measured.
    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    // The same from other stored values `set` (restParams() is this for the values as they are).
    Params restFrom(const Params& set) const;
    // The value to store for `id` so that the next note plays it at `target`, through the routes and the pad's
    // world (restFrom), found along the parameter's range (in log on a log range): the nearest it can reach when the
    // target is out of reach, and the value as it is when nothing stored there changes what plays (a world holding
    // it). With `wrap` (Möbius' morph) the target is a position in the turn, and a whole turn either way is as good.
    // `from`: the other values as they will be (default: as they are).
    float throughRoutes(ParamId id, double target, bool wrap = false) const;
    float throughRoutes(const Params& from, ParamId id, double target, bool wrap = false) const;
    // While the pad plays, whether its world sets `id` outright, so what is stored there does nothing to the sound
    // (Copedent: Morph and Stagger; Möbius: Gravity; Risset: the gate and Bell Width; Void: Space).
    bool heldByPad(ParamId id) const;
    // The Morph to store so the next note starts on chord `scene` (Auto-Morph off, as a jump leaves it), through
    // the routes: the nearest it can reach.
    float sceneMorph(int scene) const;

    // Quality, Mode, the pad's program and the voicing pack read as their names; Quality is typed as 2, 4 or 8 too.
    using TypedModel::format;
    std::string format(int id, float real) const override;
    std::optional<float> parse(int id, std::string_view text) const override;
    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;
    bool sounding() const final { return visuals().sounding; }

    float reportedSource(int s) const { return visuals().source[static_cast<std::size_t>(s)]; }
    float reportedPlayed(ParamId id) const { return visuals().played[static_cast<std::size_t>(id)]; }
    hba::kit::LaneReport reportedLane(int m) const;
    // The macros and the pad where they are, the modulators, the envelope, the expression and Random at 0, the key
    // at the root the manifold is built on (tg::restingSources: a modulator's route shown about its centre).
    ModSourceValues sourcesAtRest(const Params& set) const;

  private:
    Params restOf(const Params& set, const ModRoutes& routes, bool withPad) const;
};

} // namespace tg::ui
