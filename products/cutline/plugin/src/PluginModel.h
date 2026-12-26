// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginProcessor.h"
#include "cl/phrase.h"
#include "cl/renamed.h"
#include "cl/ui/model.h"

#include <hba/host/studio_plugin_model.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>

namespace cl {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;
    PluginModel(const PluginModel&) = delete;
    PluginModel& operator=(const PluginModel&) = delete;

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
    MacroNames macroNames() const override { return processor_.matrix.macroNames(); }
    void setMacroNames(const MacroNames& names) override;

    void refreshVisuals() override;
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
    // The last clip written: an invalid File until there is one.
    const juce::File& exportedFile(ui::ExportKind kind) const { return exported_[static_cast<std::size_t>(kind)]; }

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

    // Mutate's level: the edited scene as the kit plays it, up to two bars, with the values a variation draws.
    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;

    // A grid gesture still open is finished first, so it is a step of its own.
    void undo() override;
    void redo() override;

  private:
    // The grid's patterns are part of the sound Undo and A/B take back.
    Snapshot captureSnapshot() const override;
    void applySnapshot(const Snapshot& snapshot) override;
    RenderRequest renderRequest() const;
    RenderRequest clipRequest() const; // the clip the stage's corner hands over
    bool nothingToExport(ui::ExportKind kind) const;
    double sampleRate() const override;
    int exportScene() const;

    ui::Visuals visuals_{};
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
    mutable std::optional<RenderRequest> exportAsked_; // what exportEmpty_ was worked out for
    mutable std::array<bool, 2> exportEmpty_{};
};

} // namespace cl
