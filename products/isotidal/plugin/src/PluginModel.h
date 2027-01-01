// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginProcessor.h"
#include "so/ui/model.h"

#include <hba/host/studio_plugin_model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <optional>
#include <string>

namespace so {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;

    void set(ParamId id, float real) override;
    void setModRoute(int slot, const ModRoute& route) override;
    void setModCurve(int mod, const hba::dsp::Curve& curve) override;

    void refreshVisuals() override;
    ImagePtr image() const override { return processor_.images.get(); }
    void setImage(ImagePtr image);
    void importFile(juce::File file);
    void chooseImage() override;
    void clearImage() override { setImage({}); }
    std::string importStatus() const override { return processor_.imageImport.status; }
    bool dropHover = false;
    bool dropping() const override { return dropHover; }
    PluginProcessor::HistorySnapshot captureSnapshot() const override;
    void applySnapshot(const PluginProcessor::HistorySnapshot& snapshot) override;
    const TelemetrySnapshot& visuals() const override { return visuals_; }

    void setTouchPlay(bool active, int midiNote, int chordMode = 0) override;
    void selectAudition(ui::Audition next) override;
    ui::BounceState bounceState() const override;
    void prepareWavBounce(bool force = false) override;
    void startWavDrag() override;

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;
    void savePreset() override { savePresetAs("Custom Isotidal"); }

    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    hba::core::Level noteLevel(const Params& params) const;

  private:
    // A finished bounce and the drawings no longer show what is set.
    void restored() override {
        processor_.bouncer.invalidate();
        invalidateRest();
    }

    std::unique_ptr<juce::FileChooser> chooser_;
    BounceRequest bounceRequest() const;
    std::optional<BounceRequest> prepared_;
    bool missingFile_ = false;
    ui::Audition audition_;
    TelemetrySnapshot visuals_{};
};

} // namespace so
