// SPDX-License-Identifier: GPL-3.0-or-later
// The interface's model over the processor: host parameters with gestures and undo, the matrix and the macros'
// names, the Motion modulators' curves, the engine's telemetry, Cut, a new seed, the kept phrase, presets and the
// user's library.
#pragma once

#include "PluginProcessor.h"
#include "lc/renamed.h"
#include "lc/ui/model.h"

#include <hba/host/preset_save_dialog.h>
#include <hba/host/user_library.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace livecut {

class PluginModel final : public lc::ui::Model {
  public:
    explicit PluginModel(LivecutAudioProcessor& processor);
    ~PluginModel() override;

    void setDragSource(juce::Component* source) { dragSource_ = source; }

    using lc::ui::Model::begin;
    using lc::ui::Model::beginJoined;
    using lc::ui::Model::beginNudge;
    using lc::ui::Model::end;
    using lc::ui::Model::get;
    using lc::ui::Model::set;

    float get(lc::ParamId id) const override;
    void begin(lc::ParamId id) override;
    void beginNudge(lc::ParamId id) override;
    // A second parameter's gesture inside an edit already begun: no undo step of its own.
    void beginJoined(lc::ParamId id) override;
    void set(lc::ParamId id, float real) override;
    void end(lc::ParamId id) override;

    // The matrix (a matrix edit is one undo step: begin, set slots, end), the macros' names (a rename is one
    // step) and the drawn curves (begin a curve edit, then set as the hand moves).
    lc::ModRoute modRoute(int slot) const override;
    void setModRoute(int slot, const lc::ModRoute& route) override;
    void beginMatrixEdit() override;
    void endMatrixEdit() override;
    std::string macroName(int k) const override;
    void setMacroName(int k, const std::string& name) override;
    hba::dsp::Curve modCurve(int mod) const override;
    void setModCurve(int mod, const hba::dsp::Curve& curve) override;
    void beginCurveEdit() override { recordUndoBoundary(); }

    const lc::Telemetry& visuals() const override { return *visuals_; }
    void refreshVisuals() override;
    hba::core::MidiLearn* midiLearn() const override { return &processor_.midiLearn().table(); }

    void setCutHeld(bool held) override { processor_.setCutHeld(held); }
    void reseed() override;
    bool canStepSeed(int delta) const override;
    void stepSeed(int delta) override;

    bool phraseKept() const override { return processor_.getCaptureService().hasPhraseReady(); }
    void dragKeptPhrase() override;

    std::uint64_t barHistoryRevision() const override;
    bool hasAnyBar() const override { return processor_.getCaptureService().hasAnyBar(); }
    lc::BarHistoryView barHistory() const override;
    void togglePinBar(std::uint64_t serial) override;
    void unpinBar(std::uint64_t pinId) override;
    void auditionBar(std::uint64_t id, bool isPin) override;
    void stopAudition() override;
    void dragBarRange(std::uint64_t fromSerial, std::uint64_t toSerial) override;
    void dragPinnedBar(std::uint64_t pinId) override;
    void dragRecentBars(int barCount) override;

    float mutateAmount() const override;
    void setMutateAmount(float amount) override;
    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

    std::string presetName() const override { return processor_.presets.currentName(); }
    std::vector<lc::ui::PresetEntry> presets() const override;
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override {
        const auto current = processor_.presets.currentName();
        saveDialog_.open(
            current.empty() ? std::string("Custom Cut") : current,
            [this](const std::string& name, bool replace) { return processor_.presets.save(name, replace); },
            dragSource_);
    }

    // The player's favourites and saved shapes, kept in their user library across sessions.
    std::vector<std::string> favourites() const override {
        return library_.favourites(lc::kRenamedFavourites, presets());
    }
    bool setFavourites(const std::vector<std::string>& keys) override { return library_.setFavourites(keys); }
    std::vector<hba::kit::Shape> userShapes() const override { return library_.shapes(); }
    bool setUserShapes(const std::vector<hba::kit::Shape>& shapes) override { return library_.setShapes(shapes); }
    hba::kit::ShapeLibrary shapeLibrary() const override { return library_.shapeLibrary(); }
    bool setShapeLibrary(const hba::kit::ShapeLibrary& library) override { return library_.setShapeLibrary(library); }

    bool canUndo() const override { return processor_.history.canUndo(); }
    bool canRedo() const override { return processor_.history.canRedo(); }
    void undo() override;
    void redo() override;
    bool isSlotB() const override { return processor_.history.isSlotB(); }
    void toggleAB() override;
    void copyAB() override;

  private:
    using Snapshot = HistorySnapshot;
    Snapshot captureSnapshot() const;
    void applySnapshot(const Snapshot& snapshot);
    void recordUndoBoundary();
    void dropIfUnchanged();
    void readMatrix();
    void setInGesture(lc::ParamId id, float real);
    void exportAndDrag(const juce::Result& result, const juce::File& file);
    void syncSeedHistory();

    LivecutAudioProcessor& processor_;
    std::array<juce::RangedAudioParameter*, lc::kParamCount> params_{};
    juce::Component* dragSource_ = nullptr;
    std::unique_ptr<lc::Telemetry> visuals_ = std::make_unique<lc::Telemetry>();
    // The matrix and the names as the processor last had them, read once a frame.
    lc::ModRoutes routes_ = lc::defaultRoutes();
    lc::MacroNames names_ = lc::defaultMacroNames();
    std::uint64_t routesRevision_ = 0;
    hba::host::UserLibrary library_{"Livecut Redux"};
    hba::host::PresetSaveDialog saveDialog_;
    bool applyingSnapshot_ = false;
    int gestureDepth_ = 0;
    bool gesturePushedHistory_ = false;
    int matrixEditDepth_ = 0;
    std::uint32_t reseedCount_ = 0;
    std::vector<int> seedHistory_;
    int seedHistoryIndex_ = -1;
    // The burst of nudges under way: the snapshot its step began from, its control and its last nudge's time.
    std::optional<Snapshot> nudgeRun_;
    std::uint64_t nudgeTag_ = 0;
    std::int64_t nudgeMs_ = 0;
};

} // namespace livecut
