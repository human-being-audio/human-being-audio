// SPDX-License-Identifier: AGPL-3.0-or-later
// Everything the Cutline editor knows about the outside world: the parameters, the groove bank the grid draws and
// edits, the modulation matrix and the Motion modulators' curves, what the engine reports, the factory library,
// presets and history. The plugin implements it over the processor; the off-screen harness implements it with the
// real engine playing. On top of Cutline's own typed interface it is the studio kit's model (hba/kit/model.h),
// implemented once by forwarding (ui/src/kit_model.cpp).
#pragma once

#include <hba/kit/model.h>
#include <hba/ui/accessible_controls.h>

#include "cl/curve.h"
#include "cl/engine.h"
#include "cl/groove_state.h"
#include "cl/modulation.h"
#include "cl/params.h"
#include "cl/pattern.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace cl::ui {

// A factory pattern or fill the grid's menus can load into the edited scene.
struct LibraryPattern {
    std::string name;
    std::string category;
    Pattern pattern;
};

struct LibraryFill {
    std::string name;
    std::string category;
    Fill fill;
};

// The most note-ons one UI refresh takes from the engine (7,680 a second at 60 Hz).
inline constexpr int kMaxSentPerRefresh = 128;

// Everything the plugin's telemetry refreshes on every read (the slicer plan, ~18 KB, is copied only when it changed).
struct VisualsState {
    // Absolute bar, bar in pattern, step in bar, fill live, Repeat window, and the Density, Dynamics, Velocity and
    // Swing the drums play with: the grid resolves with these, so it shows what plays.
    PlayPosition position{};
    // The note-ons the engine sent since the last refresh, oldest first. Their sequence numbers only grow, so a
    // reader that sees the same notes twice can tell.
    std::array<SentNote, kMaxSentPerRefresh> sent{};
    int sentCount = 0;
    HeldNotes heldNotes{};
    int activeScene = 0;
    int pendingScene = -1;
    int activePadProgram = 0;
    int pendingPadProgram = -1;
    bool padEngaged = false;
    std::uint8_t midiPadMask = 0;
    int capturedClipCount = 0;
    double bpm = 172.0;
    double ppq = 0.0; // the host's position at the last block (quarter notes): the Motion modulators' clock
    // What the routes made of the parameters in the last block.
    std::array<float, kParamCount> played{};
    std::array<float, kModSourceCount> source{};
    std::array<float, kModSlotCount> route{};
    std::array<hba::dsp::LaneTime, kMotionCount> motionTime{};
    std::array<float, kMotionCount> motionSend{};
    std::array<float, kDrumLaneCount> laneFlash{};
    std::uint64_t activeNotesLow = 0;
    std::uint64_t activeNotesHigh = 0;
    int lastBlockEvents = 0;
    std::uint8_t activityMask = 0;
    bool playing = false;
    float peakLeft = 0.0f, peakRight = 0.0f; // the audition kit's output, sample peaks since the last read
};

struct Visuals : VisualsState {
    SlicerPlan slicerPlan{}; // the MIDI Slicer phrase: the engine's while playing, the model's preview while stopped
    // Identifies slicerPlan: the engine's plan revision (1..2^31-1), a preview tag with the top bit set, or 0.
    std::uint32_t slicerPlanRevision = 0;
};

// A file handed to the host by dragging the stage's corner: the clip as MIDI, or the audition kit playing it as WAV.
enum class ExportKind : std::uint8_t { midi, wav };
enum class ExportState : std::uint8_t { idle, rendering, ready, failed };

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

    // ---- Cutline's typed interface (the plugin and the harness implement this) ---------------------------------
    virtual float get(ParamId id) const = 0;
    virtual void begin(ParamId id) = 0;
    virtual void beginNudge(ParamId id) { begin(id); }
    virtual void beginJoined(ParamId id) { begin(id); }
    virtual void set(ParamId id, float real) = 0;
    virtual void end(ParamId id) = 0;

    virtual ModRoute modRoute(int slot) const = 0;
    virtual void setModRoute(int slot, const ModRoute& route) = 0;
    virtual Curve motionCurve(int motion) const = 0;
    virtual void setMotionCurve(int motion, const Curve& curve) = 0;
    virtual MacroNames macroNames() const = 0;
    virtual void setMacroNames(const MacroNames& names) = 0;

    // What the engine reported, refreshed once per frame (refreshVisuals).
    virtual const Visuals& visuals() const = 0;

    // The bank and the density maps the engine plays from. The grid resolves with these.
    virtual const GrooveState& groove() const = 0;
    // Outside a gesture, every call is its own undo step and is written to the plugin state at once. Between
    // beginGrooveEdit() and endGrooveEdit() (one press in the grid), the first call takes the one undo snapshot and
    // each call only publishes the bank to the engine; endGrooveEdit() writes the state once.
    virtual void setGrooveBank(const GrooveBank& bank) = 0;
    virtual void beginGrooveEdit() {}
    virtual void endGrooveEdit() {}
    // True between beginGrooveEdit and endGrooveEdit (the harness counts it as an open gesture).
    virtual bool grooveEditOpen() const { return false; }

    // The factory pattern and fill library, in menu order (grouped by category).
    virtual const std::vector<LibraryPattern>& patternLibrary() const {
        static const std::vector<LibraryPattern> none;
        return none;
    }
    virtual const std::vector<LibraryFill>& fillLibrary() const {
        static const std::vector<LibraryFill> none;
        return none;
    }

    // Strikes a lane's drum from the editor (an audition pad): its note goes out to the host, and the audition kit
    // sounds it when Audition is on. Lock-free; works while the transport is stopped.
    virtual void strikeLane(int lane, float velocity) = 0;

    // The clip as a file, dragged out of the stage's corner. A click renders it again.
    virtual ExportState exportState(ExportKind /*kind*/) const { return ExportState::idle; }
    virtual void renderExport(ExportKind /*kind*/) {}
    virtual void dragExport(ExportKind /*kind*/) {}
    virtual std::string exportStatus() const { return {}; }

    // A library fingerprint for preset `index`: a key for its content and a job (run on a worker thread) that
    // measures its groove. False when it cannot be measured.
    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    // ---- The studio kit's interface, forwarded to the typed one above (ui/src/kit_model.cpp) -------------------
    int paramCount() const final { return kParamCount; }
    const hba::kit::ParamInfo& param(int id) const final;
    float get(int id) const final { return get(static_cast<ParamId>(id)); }
    void begin(int id) final { begin(static_cast<ParamId>(id)); }
    void beginNudge(int id) final { beginNudge(static_cast<ParamId>(id)); }
    void beginJoined(int id) final { beginJoined(static_cast<ParamId>(id)); }
    void set(int id, float real) final { set(static_cast<ParamId>(id), real); }
    void end(int id) final { end(static_cast<ParamId>(id)); }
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
    // "Sounding" for a sequencer: the transport is running, so the routes and the modulators are playing.
    bool sounding() const final { return visuals().playing; }
    bool reportsPlayed(int id) const final { return isDestination(static_cast<ParamId>(id)); }
    float played(int id) final;

    int macroCount() const final { return kMacroCount; }
    int macroParam(int k) const final { return static_cast<int>(cl::macroParam(k)); }
    int macroSource(int k) const final { return static_cast<int>(cl::macroSource(k)); }
    std::string macroName(int k) const final;
    void setMacroName(int k, const std::string& name) final;

    int curveCount() const final { return kMotionCount; }
    std::string curveName(int index) const final;
    hba::dsp::Curve curve(int index) const final { return motionCurve(index); }
    void setCurve(int index, const hba::dsp::Curve& c) final { setMotionCurve(index, c); }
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

    // ---- For the editor's own pictures -------------------------------------------------------------------------
    // Every parameter as the drums play it now: what the engine reports while the transport runs; while it is
    // stopped, the set values with the routes applied at the host's position, the Motion modulators where they are
    // there (as the engine plays them from that position). Worked out once a frame, and again when a value is set.
    Params playedParams() const;
    // The routes applied to the values as set, at the host position `ppq`, with the modulators where they are there.
    Params paramsAt(double ppq) const;
    Params setParams() const;
    virtual ModRoutes routes() const;
    virtual MotionCurves motionCurves() const;

  protected:
    // Called at the top of refreshVisuals: the stopped played values are worked out again from here.
    void nextFrame() { ++frame_; }

  private:
    struct PlayedCache {
        std::uint64_t frame = ~std::uint64_t{0};
        double ppq = 0.0;
        Params set{};
        Params played{};
    };
    std::uint64_t frame_ = 0;
    mutable PlayedCache played_{};
};

} // namespace cl::ui
