// SPDX-License-Identifier: AGPL-3.0-or-later
// Everything the interface knows about the outside world. The plugin implements it over JUCE; the off-screen
// harness implements it with the real engine playing. On top of Torus Glide's own typed interface it is the
// studio kit's model (hba/kit/model.h), implemented once by forwarding (ui/src/kit_model.cpp).
#pragma once

#include <hba/kit/model.h>
#include <hba/ui/accessible_controls.h>

#include "tg/chord_matrix.h"
#include "tg/modulation.h"
#include "tg/modulators.h"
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

class Model : public hba::kit::Model, public hba::ui::PresetMenuHost {
  public:
    ~Model() override = default;
    using hba::kit::Model::begin;
    using hba::kit::Model::beginJoined;
    using hba::kit::Model::beginNudge;
    using hba::kit::Model::beginPair;
    using hba::kit::Model::end;
    using hba::kit::Model::endPair;
    using hba::kit::Model::format;
    using hba::kit::Model::get;
    using hba::kit::Model::param;
    using hba::kit::Model::set;

    // ---- Torus Glide's typed interface (the plugin and the harness implement this) ---------
    virtual float get(ParamId id) const = 0;
    virtual void begin(ParamId id) = 0;
    // A discrete step (wheel notch, arrow key): a burst on one control is one undo step.
    virtual void beginNudge(ParamId id) { begin(id); }
    // A second parameter's gesture inside an edit already begun: no undo step of its own.
    virtual void beginJoined(ParamId id) { begin(id); }
    virtual void beginPair(ParamId a, ParamId b) {
        begin(a);
        beginJoined(b);
    }
    virtual void set(ParamId id, float real) = 0;
    virtual void end(ParamId id) = 0;
    virtual void endPair(ParamId a, ParamId b) {
        end(a);
        end(b);
    }

    // The matrix (a matrix edit is one undo step: beginMatrixEdit, set slots, endMatrixEdit) and the Motion
    // modulators' drawn curves (beginCurveEdit, then set as the hand moves).
    virtual ModRoute modRoute(int slot) const = 0;
    virtual void setModRoute(int slot, const ModRoute& route) = 0;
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

    // Every parameter as the engine plays it: while it sounds, what it reports (the routes and the pad's world
    // applied); at rest, restParams(). Every picture draws from these.
    Params playedParams() const;
    // At rest: the next note as the routes will start it, in the engine's order (the routes, the pad's world while
    // the pad plays, the ranges, Möbius' morph): the macros and the pad where they are, the modulators, the
    // envelope, the expression and Random at 0 (tg::restingSources, the studio's convention: a modulator's route
    // shown about its centre). Where a handle's ring sits, and what it stores through.
    // Worked out again when a value or a route changes, or a new frame's telemetry arrives (invalidateRest), so a
    // drag's every step stores through what the routes do now.
    const Params& restParams() const;
    // The same from other stored values `set` (restParams() is this for the values as they are).
    Params restFrom(const Params& set) const;
    // Every value as stored.
    Params setValues() const;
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

    // ---- The studio kit's interface, forwarded to the typed one above (kit_model.cpp) -------
    int paramCount() const final { return static_cast<int>(kParamCount); }
    const hba::kit::ParamInfo& param(int id) const final;
    float get(int id) const final { return get(static_cast<ParamId>(id)); }
    void begin(int id) final { begin(static_cast<ParamId>(id)); }
    void beginNudge(int id) final { beginNudge(static_cast<ParamId>(id)); }
    void beginJoined(int id) final { beginJoined(static_cast<ParamId>(id)); }
    void beginPair(int a, int b) final { beginPair(static_cast<ParamId>(a), static_cast<ParamId>(b)); }
    void set(int id, float real) final { set(static_cast<ParamId>(id), real); }
    void end(int id) final { end(static_cast<ParamId>(id)); }
    void endPair(int a, int b) final { endPair(static_cast<ParamId>(a), static_cast<ParamId>(b)); }
    std::string format(int id, float real) const final;
    std::optional<float> parse(int id, std::string_view text) const final;
    int sourceCount() const final { return kModSourceCount; }
    hba::kit::SourceInfo source(int s) const final;
    bool sourceLevel(int s, float& value) const final;
    float reach(int param) const final;
    std::optional<float> moved(int param, float base, float sum) const final;
    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;
    int routeSlots() const final { return kModSlotCount; }
    hba::kit::Route route(int slot) const final;
    void setRoute(int slot, const hba::kit::Route& route) final;
    bool routeLevel(int slot, float& value) const final;
    bool sounding() const final { return visuals().sounding; }
    int macroCount() const final { return kMacroCount; }
    int macroParam(int k) const final { return static_cast<int>(tg::macroParam(k)); }
    int macroSource(int k) const final { return static_cast<int>(tg::macroSource(k)); }
    int curveCount() const final { return kModCount; }
    std::string curveName(int index) const final { return "Mod " + std::to_string(index + 1); }
    hba::dsp::Curve curve(int index) const final;
    void setCurve(int index, const hba::dsp::Curve& c) final;
    bool curvePlayed(int index) const final;
    void playCurve(int index) final;
    float curvePhase(int index) const final;
    std::optional<hba::dsp::LaneTime> curveTime(int index) const final;
    bool curveClock(int index, double& clock) const final;
    bool curveSend(int index, float& value) const final;
    float curveDepth(int index) const final;
    std::string stockName(int index) const final;
    bool stockValue(int index, double phase, float& value) const final;
    hba::dsp::Curve stockCurve(int index) const final;
    bool setCurveQuarters(int index, double quarters) final;
    bool reportsPlayed(int id) const final { return modDestFor(static_cast<ParamId>(id)).has_value(); }
    float played(int id) final;
    // Changes with the values the routes play at rest, so a control or a picture redraws when a macro or a route
    // moves what it shows.
    float wiredKey() const final;
    // Where a parameter is being played now, for live marks.
    float effective(ParamId id) { return played(static_cast<int>(id)); }

  protected:
    // A new frame: what the routes play at rest is worked out again when next asked.
    void invalidateRest() const { restValid_ = false; }

  private:
    ModRoutes routesNow() const;
    Params restOf(const Params& set, const ModRoutes& routes, bool withPad) const;

    mutable Params rest_ = Params::defaults();
    mutable Params restSet_ = Params::defaults();
    mutable ModRoutes restRoutes_{};
    mutable float restKey_ = 0.0f;
    mutable bool restValid_ = false;
};

} // namespace tg::ui
