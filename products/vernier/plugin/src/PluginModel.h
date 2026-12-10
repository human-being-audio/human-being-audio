// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "PluginProcessor.h"
#include "vn/ui/model.h"

#include <hba/host/parameter_gestures.h>
#include <hba/host/preset_save_dialog.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <string>

namespace vn {

class PluginModel final
    : public hba::host::ParameterGestureModel<ui::Model, ParamId, PluginProcessor::HistorySnapshot, kParamCount> {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;

    float get(ParamId id) const override;
    void set(ParamId id, float real) override;

    ModRoute modRoute(int slot) const override;
    void beginMatrixEdit() override { recordUndoBoundary(); }
    void endMatrixEdit() override { dropIfUnchanged(); }
    void setModRoute(int slot, const ModRoute& route) override;

    hba::dsp::Curve modCurve(int mod) const override { return processor_.curves.get(mod); }
    void beginCurveEdit() override { recordUndoBoundary(); }
    void setModCurve(int mod, const hba::dsp::Curve& curve) override;

    std::string macroName(int k) const override;
    void setMacroName(int k, const std::string& name) override;

    std::vector<std::string> favourites() const override;
    bool setFavourites(const std::vector<std::string>& names) override;
    std::vector<hba::kit::Shape> userShapes() const override;
    bool setUserShapes(const std::vector<hba::kit::Shape>& shapes) override;
    hba::kit::ShapeLibrary shapeLibrary() const override;
    bool setShapeLibrary(const hba::kit::ShapeLibrary& library) override;

    void refreshVisuals() override;
    const TelemetrySnapshot& visuals() const override { return visuals_; }

    void setTouchPlay(bool active, int midiNote, int chordMode = 0) override;
    ui::BounceState bounceState() const override { return processor_.bouncer.state(); }
    void prepareWavBounce(bool force = false) override;
    void startWavDrag() override;
    void setDragSource(juce::Component* source) { dragSource_ = source; }

    const SampleData* userSample() const override { return sample_.get(); }
    void chooseSample() override { processor_.samples.choose(); }
    bool loadSampleFile(const std::string& path) override;
    std::string sampleNote() const override { return processor_.samples.note(); }
    bool sampleDropHover() const override { return dropHover_; }
    void setSampleDropHover(bool over) { dropHover_ = over; }

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

    hba::core::MidiLearn* midiLearn() const override { return &processor_.midiLearn().table(); }
    std::string presetName() const override { return processor_.presets.currentName(); }
    std::vector<ui::PresetInfo> presets() const override { return processor_.presets.entries(); }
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

    float mutateAmount() const override;
    void setMutateAmount(float amount) override;
    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    hba::core::Level noteLevel(const Params& params) const;

  private:
    using Snapshot = PluginProcessor::HistorySnapshot;

    Snapshot captureSnapshot() const override;
    void applySnapshot(const Snapshot& snapshot);
    void recordUndoBoundary();

    PluginProcessor& processor_;
    TelemetrySnapshot visuals_{};
    juce::Component* dragSource_ = nullptr;
    // Held between ticks, so the pointer the editor reads stays alive while it draws.
    std::shared_ptr<const SampleData> sample_;
    std::uint32_t seenLoads_ = 0;
    bool dropHover_ = false;
    hba::host::PresetSaveDialog saveDialog_;
};

} // namespace vn
