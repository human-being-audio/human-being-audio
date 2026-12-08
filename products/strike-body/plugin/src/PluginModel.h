// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "PluginProcessor.h"

#include <hba/host/latest_render.h>
#include <hba/host/preset_save_dialog.h>
#include <hba/host/user_library.h>
#include "sb/renamed.h"
#include "sb/ui/model.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <memory>

namespace sb {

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

    void triggerAudition(Articulation art, float velocity = kShownVelocity) override;
    void runAutoAlign() override;
    void loadArchetype(ui::Archetype kind) override;

    // Mutate's amount lives in the session (hba/host/mutate_amount.h). A variation is measured as the hit it strikes,
    // its layers lined up again (Auto-Align), and once made it is named "(Mut)" and struck.
    float mutateAmount() const override;
    void setMutateAmount(float amount) override;
    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    void finishMutation(std::span<float> values) const override;
    void mutated() override;
    // The hit at `params` with the matrix and curves as they are: what mutateLevel measures.
    hba::core::Level hitLevel(const Params& params) const;

    std::string presetName() const override { return processor_.presets.currentName(); }
    std::vector<ui::PresetEntry> presets() const override { return processor_.presets.entries(); }
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override {
        const auto current = processor_.presets.currentName();
        saveDialog_.open(
            current.empty() ? std::string("Custom Strike") : current,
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

    ui::BounceState bounceState() const override { return processor_.bouncer.state(); }
    void startBounce() override;
    void dragBouncedWav() override;

    void refreshVisuals() override;
    hba::core::MidiLearn* midiLearn() const override { return &processor_.midiLearn().table(); }
    const TelemetrySnapshot& visuals() const override { return visuals_; }

    // The matrix (a matrix edit is one undo step: begin, set slots, end), the macros' names (a rename is
    // one step) and the drawn curves (begin a curve edit, then set as the hand moves).
    ModRoute modRoute(int slot) const override;
    void setModRoute(int slot, const ModRoute& route) override;
    void beginMatrixEdit() override { recordUndoBoundary(); }
    void endMatrixEdit() override { processor_.history.dropIfUnchanged(captureSnapshot()); }
    std::string macroName(int k) const override;
    void setMacroName(int k, const std::string& name) override;
    hba::dsp::Curve modCurve(int index) const override;
    void setModCurve(int index, const hba::dsp::Curve& curve) override;
    void beginCurveEdit() override { recordUndoBoundary(); }

    // The player's favourites and saved shapes, kept in their user library across sessions; the library's
    // prints (each preset's hit rendered and measured from its start); the engine's rate.
    std::vector<std::string> favourites() const override { return library_.favourites(kRenamedFavourites, presets()); }
    bool setFavourites(const std::vector<std::string>& keys) override { return library_.setFavourites(keys); }
    std::vector<hba::kit::Shape> userShapes() const override { return library_.shapes(); }
    bool setUserShapes(const std::vector<hba::kit::Shape>& shapes) override { return library_.setShapes(shapes); }
    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;
    double sampleRate() const override { return processor_.engineSampleRate(); }
    // The hit as set, rendered and measured on the model's own thread whenever what it depends on changes.
    std::shared_ptr<const Anatomy> anatomy() const override;

    // How long what is set must hold still before a finished (or running) bounce of something else is made stale:
    // a knob turned re-renders, automation that keeps moving does not cancel every render.
    static constexpr double kExportSettleMs = 150.0;

  private:
    using Snapshot = PluginProcessor::HistorySnapshot;
    // Invalidates the bounce once what is set has moved away from what it rendered and held still (above).
    void keepBounceCurrent();
    Snapshot captureSnapshot() const;
    void applySnapshot(const Snapshot& snapshot);
    void recordUndoBoundary();
    void applyParamsBatch(const Params& next, const std::string& label, bool resetModulation);
    void readMatrix();
    void requestAnatomy();

    PluginProcessor& processor_;
    std::array<juce::RangedAudioParameter*, kParamCount> params_{};
    juce::Component* dragSource_ = nullptr;
    TelemetrySnapshot visuals_{};
    // The matrix and names as the processor last had them, read once a frame.
    ModRoutes routes_{};
    MacroNames names_ = defaultMacroNames();
    bool applyingSnapshot_ = false;
    hba::host::UserLibrary library_{"Strike Body"};
    hba::host::PresetSaveDialog saveDialog_;
    // What the bounce would render now, and since when (message thread only).
    std::uint64_t bounceSeenKey_ = 0;
    double bounceSeenAt_ = 0.0;

    // The anatomy, rendered on a thread of its own from the newest request (a drag asks every frame; only the
    // newest is rendered, the ones it overtook are dropped).
    struct AnatomyRequest {
        Params params;
        ModRoutes routes;
        ModCurves curves;
        double sampleRate = 48000.0;
    };
    std::uint64_t anatomyAsked_ = 0; // the key last requested (message thread only)
    hba::host::LatestRender<AnatomyRequest, Anatomy> anatomies_;
};

} // namespace sb
