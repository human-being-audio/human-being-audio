// SPDX-License-Identifier: AGPL-3.0-or-later
// A model with Ligature's real engine behind it, for the off-screen harness and the UI tests: the song is a real
// Document, compiled and published as the plugin publishes it, and the engine runs a frame of its preview clock for
// every frame the editor draws, so the pictures show what it plays. It counts host gestures (and open matrix edits),
// so a script can check none is left open.
#pragma once

#include "lg/ui/model.h"

#include <array>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace lg::ui {

class FakeModel final : public Model {
  public:
    FakeModel();
    ~FakeModel() override;

    Document& document() override { return doc_; }
    void edit(const std::function<void(Document&)>& change) override;
    void editLive(const std::function<void(Document&)>& change) override;

    float hostValue(ParamId id) const override { return host_[static_cast<std::size_t>(id)]; }
    void hostBegin(ParamId id) override {
        auto& n = open_[static_cast<std::size_t>(id)];
        faults_ += n > 0 ? 1 : 0;
        ++n;
    }
    void hostSet(ParamId id, float real) override { host_[static_cast<std::size_t>(id)] = real; }
    void hostEnd(ParamId id) override {
        auto& n = open_[static_cast<std::size_t>(id)];
        faults_ += n <= 0 ? 1 : 0;
        n = n > 0 ? n - 1 : 0;
    }

    void launch(int section, bool direct) override;
    void fire(int bridge) override;
    void hold(int bridge, bool down) override;
    void togglePreview(ItemRef from) override;
    void auditionChord(ItemRef item, int span) override;

    const EngineTelemetry& telemetry() const override { return telemetry_; }
    void refreshVisuals() override; // a frame of the engine's clock

    void dragMidi(DragScope, ItemRef, std::optional<Role>) override {}

    std::string presetName() const override { return doc_.song().name; }
    std::vector<hba::kit::PresetInfo> presets() const override;
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override {}
    bool presetJson(int index, std::string& json) const override;
    std::vector<std::string> favourites() const override { return favourites_; }
    bool setFavourites(const std::vector<std::string>& keys) override {
        favourites_ = keys;
        return true;
    }
    std::vector<hba::kit::Shape> userShapes() const override { return shapes_; }
    bool setUserShapes(const std::vector<hba::kit::Shape>& shapes) override {
        shapes_ = shapes;
        return true;
    }

    void undo() override;
    void redo() override;
    void toggleAB() override;
    void copyAB() override { doc_.copyAB(); }

    // Harness controls.
    bool loadFile(const std::string& path);
    void loadBank(const std::string& presetPath); // every preset in the same folder
    void play(bool on);                           // the preview clock, from the item in focus
    void setParamLive(ParamId id, float real);    // as automation would
    int openGestures() const;
    // Every note-on the engine sent since the last clear: where it fell (absolute beats), its pitch and velocity.
    struct Sent {
        double beat = 0.0;
        int pitch = 0, velocity = 0, channel = 0;
    };
    const std::vector<Sent>& sent() const { return sent_; }
    void clearSent() { sent_.clear(); }
    // Runs the engine for `seconds` of audio (the harness runs a frame per refreshVisuals).
    void runFor(double seconds) { runEngine(static_cast<int>(seconds * 48000.0)); }
    // The song as a script reads it ("section.1.tonic", "chord.1.2.root", "bridge.1.bars", "groove.1.6", ...;
    // sections, chords, bridges and parts count from 1, steps from 0).
    std::optional<float> scriptValue(const std::string& key) const;

  private:
    void publish();
    void runEngine(int samples);

    struct Impl;
    std::unique_ptr<Impl> impl_;
    Document doc_;
    EngineTelemetry telemetry_{};
    std::array<float, kParamCount> host_{};
    std::array<int, kParamCount> open_{};
    int faults_ = 0;
    bool pending_ = false;
    std::vector<std::pair<std::string, std::string>> bank_; // name, json
    int preset_ = 0;
    std::vector<std::string> favourites_;
    std::vector<hba::kit::Shape> shapes_;
    std::vector<Sent> sent_;
};

} // namespace lg::ui
