// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Everything the Cutline editor knows about the outside world: the parameters, the groove bank the grid draws and
// edits, the modulation matrix and the Motion modulators' curves, what the engine reports, the factory library,
// presets and history. The plugin implements it over the processor; the off-screen harness implements it with the
// real engine playing. It is the studio kit's model over Cutline's tables (hba/kit/typed_model.h).
#pragma once

#include <hba/dsp/hit_grid.h>
#include <hba/kit/typed_model.h>

#include "cl/curve.h"
#include "cl/engine.h"
#include "cl/kit.h"
#include "cl/groove_state.h"
#include "cl/modulation.h"
#include "cl/param_help.h"
#include "cl/params.h"
#include "cl/pattern.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace cl::ui {

// A voice's hit at full velocity as the engine renders it (cl/kit_render.h), measured cell by cell
// (hba/dsp/hit_grid.h): the Kit page's heat map.
struct HitPicture {
    std::uint64_t key = 0;
    int lane = -1;             // the lane whose page asked for it
    float seconds = 0.0f;      // the time it is measured over, from the strike
    hba::dsp::hit::Cells db{}; // each cell's level re the loudest
};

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
    int pendingPadProgram = -1;
    bool padEngaged = false;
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
    bool playing = false;
    float peakLeft = 0.0f, peakRight = 0.0f; // the audition kit's output, sample peaks since the last read
};

struct Visuals : VisualsState {
    SlicerPlan slicerPlan{}; // the MIDI Slicer phrase: the engine's while playing, the model's preview while stopped
    // Identifies slicerPlan: the engine's plan revision (1..2^31-1), a preview tag with the top bit set, or 0.
    std::uint32_t slicerPlanRevision = 0;
};

// A file handed to the host by dragging the stage's corner: the clip as MIDI, or the audition kit playing it as WAV.
// renderExport writes the file before it returns, on the thread that draws, so no frame sees a render in progress.
enum class ExportKind : std::uint8_t { midi, wav };
enum class ExportState : std::uint8_t { idle, ready, failed, nothing }; // nothing: the clip is empty (clipIsEmpty)

// What the studio kit reads of Cutline beyond its tables (hba/kit/typed_model.h).
struct Kit {
    using Matrix = cl::ModMatrix;
    using Params = cl::Params;
    static constexpr auto& help = kParamHelp;
    static constexpr int macros = kMacroCount;
    static void engrave(const hba::kit::Engrave<ParamId>& engrave);
};

class Model : public hba::kit::TypedModel<Model, Kit> {
  public:
    ~Model() override = default;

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

    // A library fingerprint for preset `index`: a key for its content and a job (run on a worker thread) that
    // measures its groove. False when it cannot be measured.
    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    std::optional<float> moved(int param, float base, float sum) const final;
    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;
    // "Sounding" for a sequencer: the transport is running, so the routes and the modulators are playing.
    bool sounding() const final { return visuals().playing; }
    // Stopped, what the drums play at the host's position (playedParams).
    float played(int id) final;
    std::string macroName(int k) const final;
    void setMacroName(int k, const std::string& name) final;

    // The two Motion modulators: a length in bars and a feel, their shapes drawn or stock.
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

    // A whole new kit, every lane's voice drawn for its lane and levelled (cl/kit_render.h), or one lane's: one undo
    // step, with a host gesture for each value it moves. The same seed draws the same kit.
    void newKit(std::uint32_t seed);
    void newVoice(int lane, std::uint32_t seed);
    // A seed no press has used yet in this editor.
    virtual std::uint32_t nextKitSeed();

    // `voice`'s hit over `seconds`, rendered and measured off the message thread: the newest finished, which is an
    // earlier setting's until this one is done (its key says which), or null before the first.
    std::shared_ptr<const HitPicture> hitPicture(const kit::Voice& voice, float seconds, int lane) const;
    static std::uint64_t hitKey(const kit::Voice& voice, float seconds);
    // The next hit of `lane` as the engine will play it, at full velocity: the values as set, moved by the routes
    // with the macros, the modulators and the controllers where they are now, and Random at its centre.
    kit::Voice hitVoice(int lane) const;
    // The rate the kit plays at, which the Bus page draws at.
    virtual double sampleRate() const { return 48000.0; }

    float reportedSource(int s) const { return visuals().source[static_cast<std::size_t>(s)]; }
    float reportedPlayed(ParamId id) const { return visuals().played[static_cast<std::size_t>(id)]; }

    // Every parameter as the drums play it now: what the engine reports while the transport runs; while it is
    // stopped, the set values with the routes applied at the host's position, the Motion modulators where they are
    // there (as the engine plays them from that position). Worked out once a frame, and again when a value is set.
    Params playedParams() const;
    // The routes applied to the values as set, at the host position `ppq`, with the modulators where they are there.
    Params paramsAt(double ppq) const;
    void readAt(double ppq, ModReading& reading) const;
    Params setParams() const;
    virtual ModRoutes routes() const;
    virtual MotionCurves motionCurves() const;

  protected:
    // The harness renders each picture as it is asked for, so its screenshots repeat.
    bool renderHitsInline = false;

    // Called at the top of refreshVisuals: the stopped played values are worked out again from here.
    void nextFrame() { ++frame_; }

  private:
    struct PlayedCache {
        std::uint64_t frame = ~std::uint64_t{0};
        double ppq = 0.0;
        Params set{};
        Params played{};
        ModSourceValues sources{};
    };
    // Sets every voice value that differs from `target` as one undo step.
    void writeKit(const Params& target);

    std::uint64_t frame_ = 0;
    std::uint32_t kitSeed_ = 0;
    mutable PlayedCache played_{};
    struct HitRenderer;
    mutable std::shared_ptr<HitRenderer> hits_;
    mutable std::shared_ptr<const HitPicture> inlineHit_;
};

} // namespace cl::ui
