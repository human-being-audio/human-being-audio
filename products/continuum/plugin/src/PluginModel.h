// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "PluginProcessor.h"
#include "cn/ui/model.h"

#include <hba/host/user_library.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <memory>
#include <string>

namespace cn {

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
    const ui::Visuals& visuals() override { return visuals_; }

    ModRoute modRoute(int slot) const override;
    void setModRoute(int slot, const ModRoute& route) override;
    void beginMatrixEdit() override;
    void endMatrixEdit() override { processor_.history.dropIfUnchanged(captureSnapshot()); }
    Curve modCurve(int mod) const override;
    void setModCurve(int mod, const Curve& curve) override;
    void beginCurveEdit() override { recordUndo(); }

    std::string macroName(int k) const override;
    void setMacroName(int k, const std::string& name) override;

    std::vector<std::string> favourites() const override { return library_.favourites(); }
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

    bool canUndo() const override { return processor_.history.canUndo(); }
    bool canRedo() const override { return processor_.history.canRedo(); }
    void undo() override;
    void redo() override;
    bool isSlotB() const override { return processor_.history.isSlotB(); }
    void toggleAB() override;
    void copyAB() override;

    ui::SculptState sculptState() const override { return processor_.sculptStore.state(); }
    std::uint64_t sculptRevision() const override { return processor_.sculptStore.revision(); }
    std::string sculptLabel() const override { return processor_.sculptStore.label(); }
    std::array<std::uint8_t, kSculptHeatCols * kSculptHeatRows> sculptHeatmap() const override {
        return processor_.sculptStore.heatmap();
    }
    std::array<float, kSculptWavePoints> sculptPeaks() const override { return processor_.sculptStore.peaks(); }
    std::array<SculptBuffer::PeakShift, 16> sculptShifts() const override { return processor_.sculptStore.shifts(); }
    int sculptShiftCount() const override { return processor_.sculptStore.shiftCount(); }
    bool hasUserCorpus() const override { return processor_.sculptStore.hasUserCorpus(); }
    std::string corpusLabel() const override;

    void triggerCaptureSculpt() override { processor_.triggerCaptureSculpt(); }
    void triggerCaptureB() override { processor_.triggerCaptureB(); }
    void clearSculpt() override { processor_.sculptStore.clearSculpt(); }
    void clearUserCorpus() override { processor_.clearUserAudio(); }
    void browseAudioFile() override;
    bool loadAudioFile(const juce::File& file);

    ui::ExportState exportState() const override { return processor_.exporter.state(); }
    void bounceExport() override;
    void dragExportedFile() override;

  private:
    PluginProcessor::HistorySnapshot captureSnapshot() const;
    void applySnapshot(const PluginProcessor::HistorySnapshot& snap);
    void recordUndo(std::uint64_t tag = 0);

    PluginProcessor& processor_;
    std::array<juce::RangedAudioParameter*, kParamCount> params_{};
    juce::Component* dragSource_ = nullptr;
    ui::Visuals visuals_{};
    TelemetrySnapshot lastTel_{};
    hba::host::UserLibrary library_{"Continuum"};
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
    std::unique_ptr<juce::AlertWindow> saveDialog_;
};

} // namespace cn
