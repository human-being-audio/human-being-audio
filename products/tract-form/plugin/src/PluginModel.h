// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginProcessor.h"
#include "tf/ui/model.h"

#include <hba/host/studio_plugin_model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <optional>
#include <string>

namespace tf {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;

    void set(ParamId id, float real) override;
    void setModRoute(int slot, const ModRoute& route) override;
    void setModCurve(int mod, const hba::dsp::Curve& curve) override;

    Fseq sequence() const override { return processor_.fseq.all(); }
    void setSequence(const Fseq& value) override {
        processor_.fseq.setAll(value);
        processor_.bouncer.invalidate();
    }
    PluginProcessor::HistorySnapshot captureSnapshot() const override {
        auto s = StudioPluginModel::captureSnapshot();
        s.sequence = sequence();
        return s;
    }
    void applySnapshot(const PluginProcessor::HistorySnapshot& s) override {
        StudioPluginModel::applySnapshot(s);
        if (sequence() != s.sequence)
            setSequence(s.sequence);
    }

    std::vector<ui::PresetInfo> presets() const override {
        const auto& bank = processor_.presets.all();
        std::vector<ui::PresetInfo> list;
        list.reserve(bank.size());
        for (const auto& patch : bank)
            list.push_back({patch.name, patch.category, patch.searchTerms()});
        return list;
    }
    void refreshVisuals() override;
    const TelemetrySnapshot& visuals() const override { return visuals_; }

    void setTouchPlay(bool active, int midiNote, int chordMode = 0) override;
    void selectAudition(ui::Audition next) override;
    ui::BounceState bounceState() const override;
    void prepareWavBounce(bool force = false) override;
    void startWavDrag() override;

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;
    void savePreset() override { savePresetAs("Custom Tract Form"); }

    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    hba::core::Level noteLevel(const Params& params) const;

  private:
    // A finished bounce and the drawings no longer show what is set.
    void restored() override {
        processor_.bouncer.invalidate();
        invalidateRest();
    }

    BounceRequest bounceRequest() const;
    std::optional<BounceRequest> prepared_;
    ui::Audition audition_;
    TelemetrySnapshot visuals_{};
};

} // namespace tf
