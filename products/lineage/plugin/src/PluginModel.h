// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "PluginProcessor.h"
#include "ln/renamed.h"
#include "ln/ui/model.h"

#include <hba/host/preset_save_dialog.h>
#include <hba/host/user_library.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <memory>

namespace ln {

class PluginModel final : public ui::Model {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;

    void setDragSource(juce::Component* source) { dragSource_ = source; }

    float get(ParamId id) const override;
    void begin(ParamId id) override;
    void beginNudge(ParamId id) override;
    void beginJoined(ParamId id) override;
    void set(ParamId id, float real) override;
    void end(ParamId id) override;

    void refreshVisuals() override;
    hba::core::MidiLearn* midiLearn() const override { return &processor_.midiLearn().table(); }
    const ui::Visuals& visuals() override { return visuals_; }

    ModRoute modRoute(int slot) const override;
    void setModRoute(int slot, const ModRoute& route) override;
    void beginMatrixEdit() override;
    void endMatrixEdit() override { processor_.history.dropIfUnchanged(captureSnapshot()); }
    Curve modCurve(int mod) const override;
    void setModCurve(int mod, const Curve& curve) override;
    void beginCurveEdit() override { recordUndoBoundary(); }
    std::string macroName(int k) const override;
    void setMacroName(int k, const std::string& name) override;

    std::vector<std::string> favourites() const override { return library_.favourites(kRenamedFavourites, presets()); }
    bool setFavourites(const std::vector<std::string>& keys) override { return library_.setFavourites(keys); }
    std::vector<hba::kit::Shape> userShapes() const override { return library_.shapes(); }
    bool setUserShapes(const std::vector<hba::kit::Shape>& shapes) override { return library_.setShapes(shapes); }
    hba::kit::ShapeLibrary shapeLibrary() const override { return library_.shapeLibrary(); }
    bool setShapeLibrary(const hba::kit::ShapeLibrary& library) override { return library_.setShapeLibrary(library); }

    std::string presetName() const override { return processor_.presets.currentName(); }
    std::vector<ui::PresetInfo> presets() const override { return processor_.presets.entries(); }
    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override;

    ui::PrintState printState() const override { return processor_.printStore.state(); }
    std::uint64_t printRevision() const override { return processor_.printStore.revision(); }
    std::string printLabel() const override { return processor_.printStore.label(); }
    std::array<float, PrintBuffer::kWaveformPoints> printPeaks() const override { return peaks_; }
    bool canStepBackPrint() const override { return processor_.printStore.canStepBack(); }
    bool hasClearablePrint() const override { return processor_.printStore.hasClearablePrint(); }
    void triggerPrint(bool stackGeneration) override;
    void stepBackPrint() override;
    void clearPrint() override;
    void loadAudioFile() override;
    bool loadAudioFile(const juce::File& file);

    ui::ResampleState resampleState() const override { return processor_.resampler.state(); }
    void resample() override;
    void dragResampledFile() override;
    void setAudition(bool down) override { processor_.setAudition(down); }

    bool canUndo() const override { return processor_.history.canUndo(); }
    bool canRedo() const override { return processor_.history.canRedo(); }
    void undo() override;
    void redo() override;
    bool isSlotB() const override { return processor_.history.isSlotB(); }
    void toggleAB() override;
    void copyAB() override;

    // Mutate's amount lives in the session (hba/host/mutate_amount.h); a variation is measured as a held note plays.
    float mutateAmount() const override;
    void setMutateAmount(float amount) override;
    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    // A bar of the held F1 the library's prints play, at 2x at `params` with the matrix, curves and print as they are:
    // what mutateLevel measures.
    hba::core::Level noteLevel(const Params& params) const;

  private:
    using Snapshot = PluginProcessor::HistorySnapshot;

    Snapshot captureSnapshot() const;
    void applySnapshot(const Snapshot& snapshot);
    void recordUndoBoundary();
    void readMatrix();

    PluginProcessor& processor_;
    std::array<juce::RangedAudioParameter*, kParamCount> parameters_{};
    juce::Component* dragSource_ = nullptr;
    ui::Visuals visuals_{};
    std::array<float, PrintBuffer::kWaveformPoints> peaks_{};
    std::uint64_t lastMatrixRev_ = 0;
    std::uint64_t lastPrintRev_ = ~std::uint64_t{0};
    bool cachedHasPrint_ = false;
    int cachedPrintGen_ = 0;
    int cachedPrintRoot_ = 29;
    ModRoutes routes_ = defaultRoutes();
    MacroNames names_ = defaultMacroNames();
    hba::host::UserLibrary library_{"Lineage"};
    bool applyingSnapshot_ = false;
    int gestureDepth_ = 0;
    bool gesturePushedHistory_ = false;
    juce::int64 lastUpdateTicks_ = 0;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
    hba::host::PresetSaveDialog saveDialog_;
};

} // namespace ln
