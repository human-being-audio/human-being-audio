// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "PluginProcessor.h"
#include "StudioHistory.h"
#include "cl/phrase.h"
#include "cl/renamed.h"
#include "cl/ui/model.h"

#include <hba/host/preset_save_dialog.h>
#include <hba/host/user_library.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <memory>

namespace cl {

class PluginModel final : public ui::Model {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;
    PluginModel(const PluginModel&) = delete;
    PluginModel& operator=(const PluginModel&) = delete;

    float get(ParamId id) const override;
    void begin(ParamId id) override;
    void beginNudge(ParamId id) override;
    // A second parameter's gesture inside an edit already begun: no undo step of its own.
    void beginJoined(ParamId id) override;
    void set(ParamId id, float real) override;
    void end(ParamId id) override;

    // The matrix (a matrix edit is one undo step: begin, set slots, end; a route set outside one is its own step), the
    // macros' names (a rename is one step) and the Motion curves (begin a curve edit, then set as the hand moves).
    ModRoute modRoute(int slot) const override;
    void setModRoute(int slot, const ModRoute& route) override;
    void beginMatrixEdit() override;
    void endMatrixEdit() override;
    Curve motionCurve(int motion) const override;
    ModRoutes routes() const override;          // one copy of the matrix, not one per slot
    MotionCurves motionCurves() const override; // one copy of the curves
    void setMotionCurve(int motion, const Curve& curve) override;
    void beginCurveEdit() override { recordUndoBoundary(); }
    MacroNames macroNames() const override { return processor_.matrix.macroNames(); }
    void setMacroNames(const MacroNames& names) override;

    void refreshVisuals() override;
    hba::core::MidiLearn* midiLearn() const override { return &processor_.midiLearn().table(); }
    const ui::Visuals& visuals() const override { return visuals_; }

    const GrooveState& groove() const override;
    void setGrooveBank(const GrooveBank& bank) override;
    void beginGrooveEdit() override;
    void endGrooveEdit() override;
    bool grooveEditOpen() const override { return inGrooveEdit_; }
    const std::vector<ui::LibraryPattern>& patternLibrary() const override;
    const std::vector<ui::LibraryFill>& fillLibrary() const override;

    void strikeLane(int lane, float velocity) override;
    ui::ExportState exportState(ui::ExportKind kind) const override;
    void renderExport(ui::ExportKind kind) override;
    void dragExport(ui::ExportKind kind) override;

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

    std::string presetName() const override { return processor_.presets.currentName(); }
    std::vector<hba::kit::PresetInfo> presets() const override;
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override;
    std::vector<std::string> favourites() const override {
        return library_.favourites(kRenamedFavourites, processor_.presets.all());
    }
    bool setFavourites(const std::vector<std::string>& keys) override { return library_.setFavourites(keys); }
    hba::kit::ShapeLibrary shapeLibrary() const override { return library_.shapeLibrary(); }
    bool setShapeLibrary(const hba::kit::ShapeLibrary& lib) override { return library_.setShapeLibrary(lib); }

    bool canUndo() const override { return processor_.history.canUndo(); }
    bool canRedo() const override { return processor_.history.canRedo(); }
    void undo() override;
    void redo() override;
    bool isSlotB() const override { return processor_.history.isSlotB(); }
    void toggleAB() override;
    void copyAB() override;

    void setDragSource(juce::Component* source) { dragSource_ = source; }

  private:
    using Snapshot = PluginProcessor::HistorySnapshot;

    Snapshot captureSnapshot() const;
    void applySnapshot(const Snapshot& snapshot);
    void recordUndoBoundary();
    RenderRequest renderRequest() const;
    int exportScene() const;

    PluginProcessor& processor_;
    std::array<juce::RangedAudioParameter*, kParamCount> parameters_{};
    ui::Visuals visuals_{};
    bool applyingSnapshot_ = false;
    int matrixEditDepth_ = 0;         // open beginMatrixEdit calls
    bool inGrooveEdit_ = false;       // between beginGrooveEdit and endGrooveEdit
    bool grooveEditSnapshot_ = false; // this gesture has taken its undo snapshot
    bool grooveEditDirty_ = false;    // this gesture changed the bank: its end writes the state
    mutable GrooveState groove_{};
    mutable std::uint32_t grooveRevision_ = 0xffffffffu; // never equal to the store's first revision
    SlicerPlan previewPlan_{};                           // the slicer phrase shown while the transport is stopped
    SlicerInputs previewInputs_{};                       // what previewPlan_ was compiled from
    std::uint32_t previewSerial_ = 0;                    // bumps on every preview compile (tags visuals_.slicerPlan)
    std::array<juce::File, 2> exported_{};               // the last MIDI and WAV written
    std::array<bool, 2> exportFailed_{};
    hba::host::UserLibrary library_{"Cutline"};
    hba::host::PresetSaveDialog saveDialog_;
    juce::Component* dragSource_ = nullptr;
};

} // namespace cl
