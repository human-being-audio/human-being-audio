// The interface's view of the plugin: parameters through the host, visuals from the processor's
// analysis, the matrix, curves and macro names from the processor, presets from its bank, and the
// player's favourites and saved shapes from their user library. Message thread only.
#pragma once

#include "PluginProcessor.h"
#include "StudioHistory.h"
#include "tf/renamed.h"
#include "tf/ui/model.h"

#include <hba/host/preset_save_dialog.h>
#include <hba/host/user_library.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <memory>

namespace tf {

class PluginModel final : public ui::Model {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;

    float get(ParamId id) const override;
    void begin(ParamId id) override;
    void beginNudge(ParamId id) override;
    void beginJoined(ParamId id) override;
    void set(ParamId id, float real) override;
    void end(ParamId id) override;

    void refreshVisuals() override;
    hba::core::MidiLearn* midiLearn() const override { return &processor_.midiLearn().table(); }
    const ui::Visuals& visuals() override;

    ModRoute modRoute(int slot) const override;
    void setModRoute(int slot, const ModRoute& route) override;
    void beginMatrixEdit() override;
    void endMatrixEdit() override { processor_.history.dropIfUnchanged(captureSnapshot()); }
    Curve modCurve(int mod) const override;
    void setModCurve(int mod, const Curve& curve) override;
    void beginCurveEdit() override;
    std::string macroName(int k) const override;
    void setMacroName(int k, const std::string& name) override;

    std::vector<std::string> favourites() const override { return library_.favourites(kRenamedFavourites, presets()); }
    bool setFavourites(const std::vector<std::string>& keys) override { return library_.setFavourites(keys); }
    std::vector<hba::kit::Shape> userShapes() const override { return library_.shapes(); }
    bool setUserShapes(const std::vector<hba::kit::Shape>& shapes) override { return library_.setShapes(shapes); }
    hba::kit::ShapeLibrary shapeLibrary() const override { return library_.shapeLibrary(); }
    bool setShapeLibrary(const hba::kit::ShapeLibrary& library) override { return library_.setShapeLibrary(library); }

    std::string presetName() const override;
    std::vector<ui::PresetInfo> presets() const override;
    bool presetParams(int index, Params& out) const override;
    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override;

    ui::ResampleState resampleState() const override;
    void resample() override;
    void dragResampledFile() override;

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
    // Half a bar of the held F1 the exports play, at 2x, at `params` with the matrix and curves as they are: what
    // mutateLevel measures.
    hba::core::Level noteLevel(const Params& params) const;
    void setAudition(bool down) override { processor_.setAudition(down); }

    // The component whose window file drags start from: the editor.
    void setDragSource(juce::Component* source) { dragSource_ = source; }

  private:
    using Snapshot = PluginProcessor::HistorySnapshot;

    Snapshot captureSnapshot() const;
    void applySnapshot(const Snapshot& snapshot);
    void recordUndoBoundary();

    PluginProcessor& processor_;
    std::array<juce::RangedAudioParameter*, kParamCount> parameters_{};
    ui::Visuals visuals_;
    // The matrix and the names as the processor last had them, read once a frame: every control asks
    // for its routes each tick.
    ModRoutes routes_ = defaultRoutes();
    MacroNames names_ = defaultMacroNames();
    void readMatrix();
    hba::host::UserLibrary library_{"Tract Form"};
    bool applyingSnapshot_ = false;
    juce::int64 lastUpdateTicks_ = 0;
    hba::host::PresetSaveDialog saveDialog_;
    juce::Component* dragSource_ = nullptr;
};

} // namespace tf
