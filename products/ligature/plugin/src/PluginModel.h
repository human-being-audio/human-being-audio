// SPDX-License-Identifier: AGPL-3.0-or-later
// The editor's model over the processor (message thread only): the document, the host parameters with their
// gestures, the performance commands, the engine's telemetry once a frame, presets, and the player's favourites and
// saved shapes from their user library.
#pragma once

#include "PluginProcessor.h"
#include "lg/renamed.h"
#include "lg/ui/model.h"

#include <hba/host/preset_save_dialog.h>
#include <hba/host/user_library.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

namespace lg {

class PluginModel final : public ui::Model {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;

    Document& document() override { return processor_.document(); }
    void edit(const std::function<void(Document&)>& change) override;
    void editLive(const std::function<void(Document&)>& change) override;

    float hostValue(ParamId id) const override { return processor_.paramValue(id); }
    void hostBegin(ParamId id) override;
    void hostSet(ParamId id, float real) override;
    void hostEnd(ParamId id) override;

    void launch(int section, bool direct) override;
    void fire(int bridge) override;
    void hold(int bridge, bool down) override;
    void togglePreview(ItemRef from) override;
    void auditionChord(ItemRef item, int span) override;

    bool leaderFound() const override { return processor_.leaderFound(); }
    int linkedSatelliteCount() const override { return processor_.linkedSatelliteCount(); }
    std::optional<Chord> playedChord() const override { return processor_.playedChord(); }
    bool sidechainActive() const override { return processor_.sidechainActive(); }
    std::uint16_t detectedKickMask() const override { return processor_.detectedKickMask(); }
    bool riffRecording() const override { return processor_.riffRecording(); }
    int capturedRiffNoteCount() const override { return processor_.capturedRiffNoteCount(); }
    void toggleRiffCapture(int section) override { processor_.toggleRiffCapture(section); }

    void refreshVisuals() override;
    hba::core::MidiLearn* midiLearn() const override { return &processor_.midiLearn().table(); }
    const EngineTelemetry& telemetry() const override { return telemetry_; }

    void dragMidi(ui::DragScope scope, ItemRef item, std::optional<Role> role) override;
    std::string exportStatus() const override { return status_; }

    std::string presetName() const override { return processor_.presetName(); }
    std::vector<hba::kit::PresetInfo> presets() const override;
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override;
    bool presetJson(int index, std::string& json) const override;

    std::vector<std::string> favourites() const override { return library_.favourites(kRenamedFavourites, presets()); }
    bool setFavourites(const std::vector<std::string>& keys) override { return library_.setFavourites(keys); }
    std::vector<hba::kit::Shape> userShapes() const override { return library_.shapes(); }
    bool setUserShapes(const std::vector<hba::kit::Shape>& shapes) override { return library_.setShapes(shapes); }
    hba::kit::ShapeLibrary shapeLibrary() const override { return library_.shapeLibrary(); }
    bool setShapeLibrary(const hba::kit::ShapeLibrary& library) override { return library_.setShapeLibrary(library); }

    void undo() override;
    void redo() override;
    void toggleAB() override;
    void copyAB() override;

    void setDragSource(juce::Component* source) { dragSource_ = source; }

  private:
    static std::int16_t itemCode(ItemRef item) noexcept;
    bool following() const { return processor_.outputRole() >= 0; }

    PluginProcessor& processor_;
    EngineTelemetry telemetry_{};
    bool pendingPublish_ = false;
    std::string status_;
    hba::host::PresetSaveDialog saveDialog_;
    juce::Component* dragSource_ = nullptr;
    hba::host::UserLibrary library_{"Ligature"};
};

} // namespace lg
