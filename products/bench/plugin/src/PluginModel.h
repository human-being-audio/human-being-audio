// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "PluginProcessor.h"
#include "bn/renamed.h"
#include "bn/ui/model.h"

#include <hba/host/preset_save_dialog.h>
#include <hba/host/user_library.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <memory>
#include <string>

namespace bn {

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
    void beginCurveEdit() override { recordUndo(); }

    MapCurve lutCurve() const override { return processor_.matrix.lutCurve(); }
    void setLutCurve(const MapCurve& curve) override;
    void beginLutEdit() override { recordUndo(); }
    void endLutEdit() override { processor_.history.dropIfUnchanged(captureSnapshot()); }
    std::uint64_t lutRevision() const override { return processor_.matrix.lutRevision(); }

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

    bool canUndo() const override { return processor_.history.canUndo(); }
    bool canRedo() const override { return processor_.history.canRedo(); }
    void undo() override;
    void redo() override;
    bool isSlotB() const override { return processor_.history.isSlotB(); }
    void toggleAB() override;
    void copyAB() override;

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
    EngineTelemetry lastTel_{};
    hba::host::UserLibrary library_{"Bench"};
    hba::host::PresetSaveDialog saveDialog_;
};

} // namespace bn
