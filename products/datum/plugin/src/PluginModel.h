// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "PluginProcessor.h"

#include <hba/host/latest_render.h>
#include <hba/host/preset_save_dialog.h>
#include <hba/host/user_library.h>
#include "dt/ui/model.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <memory>

namespace dt {

class PluginModel final : public ui::Model {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;
    PluginModel(const PluginModel&) = delete;
    PluginModel& operator=(const PluginModel&) = delete;

    void setDragSource(juce::Component* source) { dragSource_ = source; }

    float get(ParamId id) const override;
    void begin(ParamId id) override;
    void beginNudge(ParamId id) override;
    // A second parameter's gesture inside an edit already begun: no undo step of its own.
    void beginJoined(ParamId id) override;
    void set(ParamId id, float real) override;
    void end(ParamId id) override;

    void refreshVisuals() override;
    hba::core::MidiLearn* midiLearn() const override { return &processor_.midiLearn().table(); }
    const TelemetrySnapshot& visuals() const override { return visuals_; }
    double sampleRate() const override { return processor_.engineSampleRate(); }
    // The next hit as set, rendered and measured on the model's own thread whenever what it depends on changes.
    std::shared_ptr<const HitPicture> hitPicture() const override;

    hba::dsp::EnvelopeCurve pitchCurve() const override { return processor_.stateStore.pitchCurve(); }
    hba::dsp::EnvelopeCurve ampCurve() const override { return processor_.stateStore.ampCurve(); }
    void setPitchCurve(const hba::dsp::EnvelopeCurve& curve) override;
    void setAmpCurve(const hba::dsp::EnvelopeCurve& curve) override;

    ComposePattern pattern() const override { return processor_.stateStore.pattern(); }
    void setPattern(const ComposePattern& pattern) override;

    // A pattern or curve edit is one undo step: begin on the press, set as the hand moves, end on the release. A
    // double-click's second press joins the step its first press made.
    void beginPatternEdit() override;
    void endPatternEdit() override;
    void beginJoinedPatternEdit() override;
    void beginEnvelopeEdit() override { beginPatternEdit(); }
    void endEnvelopeEdit() override { endPatternEdit(); }

    void triggerAudition(int slot, float velocity) override;

    std::string clickSampleName() const override { return processor_.clickStore.name(); }
    bool hasClickSample() const override { return processor_.clickStore.hasSample(); }
    void browseClickSample() override;
    // A click dropped on the editor or chosen in the browser: loaded and auto-aligned, the WAV corners made stale,
    // and the Sample mix raised to be heard if it was all but off.
    bool loadClickFile(const juce::File& file);
    void alignClickSample() override;
    void clearClickSample() override;

    void matchSubLinkPhase() override;

    ui::ExportState exportState(ui::ExportKind kind) const override;
    void startExport(ui::ExportKind kind) override;
    void dragExport(ui::ExportKind kind) override;
    void dragPatternMidi() override;

    std::string presetName() const override { return processor_.presets.currentName(); }
    std::vector<ui::PresetInfo> presets() const override { return processor_.presets.entries(); }
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override {
        const auto current = processor_.presets.currentName();
        saveDialog_.open(
            current.empty() ? std::string("Custom Datum") : current,
            [this](const std::string& name, bool replace) { return processor_.presets.save(name, replace); },
            dragSource_);
    }

    bool canUndo() const override { return processor_.history.canUndo(); }
    bool canRedo() const override { return processor_.history.canRedo(); }
    void undo() override;
    void redo() override;
    bool isSlotB() const override { return processor_.history.isSlotB(); }
    void toggleAB() override;
    void copyAB() override;

    // The matrix, the modulators' curves and the macros' names (session state, not host parameters). A matrix
    // or curve edit is one undo step: begin, set as the hand moves, end (which drops the step when nothing
    // changed). A rename is one step.
    ModRoute modRoute(int slot) const override;
    void setModRoute(int slot, const ModRoute& route) override;
    void beginMatrixEdit() override { recordUndoBoundary(); }
    void endMatrixEdit() override { processor_.history.dropIfUnchanged(captureSnapshot()); }
    hba::dsp::Curve modCurve(int modulator) const override;
    void setModCurve(int modulator, const hba::dsp::Curve& curve) override;
    void beginCurveEdit() override { recordUndoBoundary(); }
    // Closes a curve edit begun outside the kit, dropping its step when nothing changed.
    void endCurveEdit() { processor_.history.dropIfUnchanged(captureSnapshot()); }
    std::string macroName(int k) const override;
    void setMacroName(int k, const std::string& name) override;

    // The player's favourites and saved shapes, kept in their user library across sessions; the library's
    // prints (each preset's hit rendered and measured from its start).
    std::vector<std::string> favourites() const override { return library_.favourites(); }
    bool setFavourites(const std::vector<std::string>& keys) override { return library_.setFavourites(keys); }
    std::vector<hba::kit::Shape> userShapes() const override { return library_.shapes(); }
    bool setUserShapes(const std::vector<hba::kit::Shape>& shapes) override { return library_.setShapes(shapes); }
    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

    // Preset-level actions, from the preset menu: each one undo step. The starting points applyArchetype builds, in
    // its order, by the names the menu lists and the preset takes.
    static constexpr std::array<const char*, 7> kStartingPoints{
        "Neuro Core 52", "Twin-T 808", "Analog 909", "Tech Membrane", "Halftime 41", "Pure Sub 46", "Scalpel Snap"};
    void applyArchetype(int archetypeIndex);

    // Mutate's amount lives in the session (hba/host/mutate_amount.h); a variation is measured as the hit Strike plays
    // and auditioned once made.
    float mutateAmount() const override;
    void setMutateAmount(float amount) override;
    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    void mutated() override;
    // The preview hit at `params` with the patch, click and rate as they are: what mutateLevel measures.
    hba::core::Level hitLevel(const Params& params) const;

    // How long what is set must hold still before a finished (or running) export of something else is made stale:
    // a knob turned or a tempo changed re-renders, automation that keeps moving does not cancel every render.
    static constexpr double kExportSettleMs = 150.0;

  private:
    using Snapshot = PluginProcessor::HistorySnapshot;
    void requestHitPicture(const Params& params, const Patch& patch, double rate, std::uint64_t clickVersion);
    // Invalidates the export once what is set has moved away from what it rendered and held still (above).
    void keepExportCurrent(std::uint64_t stateKey, const ComposePattern& pattern);
    Snapshot captureSnapshot() const;
    void applySnapshot(const Snapshot& snapshot);
    void recordUndoBoundary();

    PluginProcessor& processor_;
    std::array<juce::RangedAudioParameter*, kParamCount> params_{};
    juce::Component* dragSource_ = nullptr;
    TelemetrySnapshot visuals_{};
    hba::host::UserLibrary library_{"Datum"};
    hba::host::PresetSaveDialog saveDialog_;
    bool applyingSnapshot_ = false;
    int editing_ = 0;              // pattern or curve edits open
    Snapshot editStart_{};         // the state a pattern or curve edit began on
    bool lastEditChanged_ = false; // the last pattern or curve edit changed something (a double-click joins it)

    // What the export would render now, and since when (message thread only).
    std::uint64_t exportSeenKey_ = 0;
    double exportSeenAt_ = 0.0;
    // Lets an asynchronous file chooser's answer reach this model only while it exists.
    std::shared_ptr<PluginModel*> self_ = std::make_shared<PluginModel*>(this);

    // The hit picture, rendered on a thread of its own from the newest request (a drag asks every frame; only the
    // newest is rendered).
    struct HitRequest {
        Params params = Params::defaults();
        Patch patch{};
        ClickSample click{};
        double sampleRate = 48000.0;
        std::uint64_t key = 0;
    };
    std::uint64_t hitAsked_ = 0; // the key last requested (message thread only)
    hba::host::LatestRender<HitRequest, HitPicture> hits_;
};

} // namespace dt
