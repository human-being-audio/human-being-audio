// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "LinkProcessor.h"
#include "lg/ui/link_editor.h"

#include <hba/host/plugin_editor.h>

#include <functional>
#include <string>

namespace lg {

class LinkPluginModel final : public ui::LinkModel {
  public:
    explicit LinkPluginModel(LinkProcessor& processor) : processor_(processor) {}

    Document& document() override { return processor_.document(); }
    int role() const override { return processor_.role(); }
    void setRole(int r) override { processor_.setRole(r); }
    int linkGroup() const override { return processor_.linkGroup(); }
    void setLinkGroup(int g) override { processor_.setLinkGroup(g); }
    int midiOutChannel() const override { return processor_.midiOutChannel(); }
    void setMidiOutChannel(int ch) override { processor_.setMidiOutChannel(ch); }
    bool audition() const override { return processor_.audition(); }
    void setAudition(bool on) override { processor_.setAudition(on); }
    bool leaderFound() const override { return processor_.leaderFound(); }
    std::string leaderSongName() const override { return processor_.leaderSongName(); }
    int linkedSatelliteCount() const override { return processor_.linkedSatelliteCount(); }

    void refreshVisuals() override { telemetry_ = processor_.telemetry(); }
    const EngineTelemetry& telemetry() override { return telemetry_; }

    void remoteStepStyle(int delta) override;
    void remoteMutate(Mutation m) override;
    void remoteToggleLock() override;
    void remoteToggleMute() override;
    void remoteToggleSolo() override;
    void remoteStepRegister(int delta) override;

    void dragMidi(ui::DragScope scope, ItemRef item) override;
    std::string exportStatus() const override { return status_; }
    void setDragSource(juce::Component* source) { dragSource_ = source; }

    // StudioPluginEditor preset-menu hooks (unused by satellite UI, satisfied for template instantiation).
    std::function<void(visage::Frame&)> openHostPresetMenu;
    std::vector<hba::kit::PresetInfo> presets() const { return {}; }
    std::string presetName() const { return {}; }
    void loadPreset(int) {}
    void savePreset() {}
    bool isSlotB() const { return false; }
    void copyAB() {}

  private:
    LinkProcessor& processor_;
    EngineTelemetry telemetry_{};
    std::string status_;
    juce::Component* dragSource_ = nullptr;
};

class LinkPluginEditor final : public hba::host::StudioPluginEditor<LinkProcessor, LinkPluginModel, ui::LinkEditor> {
  public:
    explicit LinkPluginEditor(LinkProcessor& processor);
};

} // namespace lg
