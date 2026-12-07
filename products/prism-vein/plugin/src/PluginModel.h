// SPDX-License-Identifier: AGPL-3.0-or-later
// The interface's model over the processor: host parameters with gestures and undo, the matrix and the macros'
// names, the Motion modulators' curves, the chords, the engine's telemetry, presets and the user's library.
#pragma once

#include "PluginProcessor.h"
#include "pv/ui/model.h"

#include <hba/host/preset_save_dialog.h>
#include <hba/host/user_library.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>

namespace pv {

class PluginModel final : public ui::Model {
  public:
    explicit PluginModel(PluginProcessor& processor);

    float get(ParamId id) const override;
    void begin(ParamId id) override;
    void beginNudge(ParamId id) override;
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

    Chords chords() const override { return chords_; }
    void setChord(int slot, const Chord& chord) override;
    bool captureHeldChord(int slot) override;

    const TelemetrySnapshot& visuals() const override { return visuals_; }
    void refreshVisuals() override;
    hba::core::MidiLearn* midiLearn() const override { return &processor_.midiLearn().table(); }

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

    std::string presetName() const override { return processor_.presets.currentName(); }
    std::vector<ui::PresetEntry> presets() const override { return processor_.presets.entries(); }
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override {
        const auto current = processor_.presets.currentName();
        saveDialog_.open(
            current.empty() ? std::string("My Prism") : current,
            [this](const std::string& name, bool replace) { return processor_.presets.save(name, replace); });
    }

    std::vector<std::string> favourites() const override { return library_.favourites(); }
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
    void readStores();

    PluginProcessor& processor_;
    std::array<juce::RangedAudioParameter*, kParamCount> params_{};
    TelemetrySnapshot visuals_{};
    // The matrix, the names and the chords as the processor last had them, read once a frame.
    ModRoutes routes_ = defaultRoutes();
    MacroNames names_ = defaultMacroNames();
    Chords chords_ = defaultChords();
    std::uint64_t routesRevision_ = 0;
    std::uint64_t chordsRevision_ = 0;
    hba::host::UserLibrary library_{"Prism Vein"};
    hba::host::PresetSaveDialog saveDialog_;
    bool applyingSnapshot_ = false;
    int gestureDepth_ = 0;
    bool gesturePushedHistory_ = false;
};

} // namespace pv
