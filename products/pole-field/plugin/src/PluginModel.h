// SPDX-License-Identifier: AGPL-3.0-or-later
// The interface's model over the processor: host parameters with gestures and undo, the matrix and the macros'
// names, the Motion modulators' curves, the Imprint Cube's corners, the engine's telemetry and the measured audio,
// presets and the user's library.
#pragma once

#include "PluginProcessor.h"
#include "StudioHistory.h"
#include "pf/renamed.h"
#include "pf/ui/model.h"

#include <hba/host/preset_save_dialog.h>
#include <hba/host/user_library.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <memory>
#include <string>

namespace pf {

class PluginModel final : public ui::Model {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;

    float get(ParamId id) const override;
    void begin(ParamId id) override;
    void beginNudge(ParamId id) override;
    // A second parameter's gesture inside an edit already begun: no undo step of its own.
    void beginJoined(ParamId id) override;
    void set(ParamId id, float real) override;
    void end(ParamId id) override;

    ModRoute modRoute(int slot) const override;
    void setModRoute(int slot, const ModRoute& route) override;
    void beginMatrixEdit() override { recordUndoBoundary(); }
    void endMatrixEdit() override { dropIfUnchanged(); }
    std::string macroName(int k) const override;
    void setMacroName(int k, const std::string& name) override;
    hba::dsp::Curve modCurve(int mod) const override;
    void setModCurve(int mod, const hba::dsp::Curve& curve) override;
    void beginCurveEdit() override { recordUndoBoundary(); }

    ImprintData imprint() const override { return processor_.imprint.get(); }
    std::string imprintSlotLabel(int slot) const override { return processor_.imprint.slotLabel(slot); }
    void browseImprintAudioSlot(int slot) override;
    bool captureLiveImprint(int slot) override;
    void clearImprintSlot(int slot) override;
    // A file dropped on the editor: imprinted into `slot` as one undo step. False if it could not be read.
    bool imprintFileToSlot(const juce::File& file, int slot);

    const ui::Visuals& visuals() const override { return visuals_; }
    void refreshVisuals() override;
    hba::core::MidiLearn* midiLearn() const override { return &processor_.midiLearn().table(); }

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

    std::string presetName() const override { return processor_.presets.currentName(); }
    std::vector<ui::PresetInfo> presets() const override;
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override;

    std::vector<std::string> favourites() const override { return library_.favourites(kRenamedFavourites, presets()); }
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
    using Snapshot = PluginProcessor::HistorySnapshot;
    Snapshot captureSnapshot() const;
    void applySnapshot(const Snapshot& snapshot);
    void recordUndoBoundary();
    void dropIfUnchanged();
    void readMatrix();
    void switchToImprintCube();

    PluginProcessor& processor_;
    std::array<juce::RangedAudioParameter*, kParamCount> params_{};
    ui::Visuals visuals_{};
    ModRoutes routes_ = defaultRoutes();
    MacroNames names_ = defaultMacroNames();
    std::uint64_t routesRevision_ = 0;
    hba::host::UserLibrary library_{"Pole Field"};
    bool applyingSnapshot_ = false;
    int gestureDepth_ = 0;
    bool gesturePushedHistory_ = false;
    juce::int64 lastUpdateTicks_ = 0;
    hba::host::PresetSaveDialog saveDialog_;
    std::unique_ptr<juce::FileChooser> fileChooser_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

} // namespace pf
