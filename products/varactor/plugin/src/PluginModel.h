// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginProcessor.h"
#include "vr/ui/model.h"

#include <hba/host/latest_render.h>
#include <hba/host/studio_plugin_model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace vr {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;

    void set(ParamId id, float real) override;
    void setModRoute(int slot, const ModRoute& route) override;
    void setModCurve(int mod, const hba::dsp::Curve& curve) override;

    SeqPattern sequence() const override { return processor_.sequence.get(); }
    std::uint64_t sequenceRevision() const override { return processor_.sequence.revision(); }
    void beginSeqEdit() override;
    void endSeqEdit() override;
    void setSequence(const SeqPattern& seq) override;

    void refreshVisuals() override;
    const TelemetrySnapshot& visuals() const override { return visuals_; }

    void triggerPing(float strength = 1.0f) override { processor_.enqueuePing(strength); }
    void setTouchPlay(bool active, int midiNote, int chordMode = 0) override;
    ui::BounceState bounceState() const override;
    void prepareWavBounce(bool force = false) override;
    void startWavDrag() override;
    void prepareMidi() override;
    bool midiReady() const override { return sequenceFile() != nullptr; }
    void startMidiDrag() override;
    struct SequenceFile {
        std::vector<std::uint8_t> bytes;
        int press = 0;
    };
    // The file the last press asked for, or null until it is written.
    std::shared_ptr<const SequenceFile> sequenceFile() const;

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;
    void savePreset() override { savePresetAs("Custom Varactor"); }

    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    hba::core::Level noteLevel(const Params& params) const;

  private:
    Snapshot captureSnapshot() const override;
    void applySnapshot(const Snapshot& snapshot) override;
    void restored() override;
    BounceRequest bounceRequest() const;

    std::optional<BounceRequest> prepared_; // what the finished bounce plays
    TelemetrySnapshot visuals_{};
    int seqEditDepth_ = 0;
    bool seqDirty_ = false;

    // Modulated Swing or Step Gate has the engine play the whole sequence, too long for the message thread.
    struct SequencePress {
        BounceRequest sound{};
        int press = 0;
    };
    std::optional<BounceRequest> pressed_; // what the newest file plays, written or not
    std::atomic<int> press_{0};            // a newer one cancels the file being written
    hba::host::LatestRender<SequencePress, SequenceFile> sequenceFiles_;
};

} // namespace vr
