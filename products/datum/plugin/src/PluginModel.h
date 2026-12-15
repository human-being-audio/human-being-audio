// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "PluginProcessor.h"

#include <hba/host/latest_render.h>
#include <hba/host/studio_plugin_model.h>
#include "dt/ui/model.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <memory>

namespace dt {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;
    PluginModel(const PluginModel&) = delete;
    PluginModel& operator=(const PluginModel&) = delete;

    void refreshVisuals() override;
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

    void savePreset() override { savePresetAs("Custom Kick Stencil"); }

    // The matrix, the modulators' curves and the macros' names (session state, not host parameters). A matrix
    // or curve edit is one undo step: begin, set as the hand moves, end (which drops the step when nothing
    // changed). A rename is one step.
    ModRoute modRoute(int slot) const override;
    void setModRoute(int slot, const ModRoute& route) override;
    void beginMatrixEdit() override { recordUndoBoundary(); }
    void endMatrixEdit() override { dropIfUnchanged(); }
    hba::dsp::Curve modCurve(int modulator) const override;
    void setModCurve(int modulator, const hba::dsp::Curve& curve) override;
    void beginCurveEdit() override { recordUndoBoundary(); }
    // Closes a curve edit begun outside the kit, dropping its step when nothing changed.
    void endCurveEdit() { dropIfUnchanged(); }
    std::string macroName(int k) const override;
    void setMacroName(int k, const std::string& name) override;

    // The library's prints (each preset's hit rendered and measured from its start).
    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

    // Preset-level actions, from the preset menu: each one undo step. The starting points applyArchetype builds, in
    // its order, by the names the menu lists and the preset takes.
    static constexpr std::array<const char*, 7> kStartingPoints{
        "Neuro Core 52", "Twin-T 808", "Analog 909", "Tech Membrane", "Halftime 41", "Pure Sub 46", "Scalpel Snap"};
    void applyArchetype(int archetypeIndex);

    // A variation is measured as the hit Strike plays and auditioned once made.
    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    void mutated() override;
    // The preview hit at `params` with the patch, click and rate as they are: what mutateLevel measures.
    hba::core::Level hitLevel(const Params& params) const;

    // How long what is set must hold still before a finished (or running) export of something else is made stale:
    // a knob turned or a tempo changed re-renders, automation that keeps moving does not cancel every render.
    static constexpr double kExportSettleMs = 150.0;

  private:
    void requestHitPicture(const Params& params, const Patch& patch, double rate, std::uint64_t key);
    // Invalidates the export once what is set has moved away from what it rendered and held still (above).
    void keepExportCurrent(std::uint64_t stateKey, const ComposePattern& pattern);
    // The patch and the macros' names are part of the sound Undo and A/B take back.
    Snapshot captureSnapshot() const override;
    void applySnapshot(const Snapshot& snapshot) override;
    void restored() override;
    // A new step: a later double-click has nothing of the last pattern edit to join.
    void recordUndoBoundary();

    TelemetrySnapshot visuals_{};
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
