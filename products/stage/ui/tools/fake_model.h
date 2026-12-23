// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// A model with Stage's real engine behind it, for the off-screen harness and the UI tests: while it plays, every frame
// passes a frame of the test material (hba/core/test_signals.h: a bass line and drums at 172 BPM, a MIDI note held)
// through the engine with the transport rolling, so the pictures show what it plays; stopped, it passes silence with
// the transport stopped. It counts host gestures (and open matrix edits), so a script can check none is left open.
#pragma once

#include "st/engine.h"
#include "st/preset.h"
#include "st/ui/model.h"

#include <hba/core/midi_learn.h>
#include <hba/kit/snapshot_gestures.h>

#include <array>
#include <memory>
#include <string>
#include <vector>

namespace st::ui {

class FakeModel final : public hba::kit::SnapshotGestures<Model> {
  public:
    FakeModel();

    float get(ParamId id) const override { return params_[id]; }
    void set(ParamId id, float real) override { params_.set(id, real); }

    ModRoute modRoute(int slot) const override { return routes_[static_cast<std::size_t>(slot)]; }
    void setModRoute(int slot, const ModRoute& route) override { routes_[static_cast<std::size_t>(slot)] = route; }
    hba::dsp::Curve modCurve(int mod) const override { return curves_[static_cast<std::size_t>(mod)]; }
    void setModCurve(int mod, const hba::dsp::Curve& curve) override { curves_[static_cast<std::size_t>(mod)] = curve; }
    std::string macroName(int k) const override { return names_[static_cast<std::size_t>(k)]; }
    void setMacroName(int k, const std::string& name) override { names_[static_cast<std::size_t>(k)] = name; }

    const Visuals& visuals() const override { return visuals_; }
    int trackRole() const override { return role_; }
    void setTrackRole(int role) override { role_ = role; }
    void refreshVisuals() override; // a frame of audio through the engine

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;
    std::string presetName() const override { return name_; }
    std::vector<PresetInfo> presets() const override;
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override {}
    std::vector<std::string> favourites() const override { return favourites_; }
    bool setFavourites(const std::vector<std::string>& keys) override {
        favourites_ = keys;
        return true;
    }
    std::vector<hba::kit::Shape> userShapes() const override { return shapes_.shapes; }
    bool setUserShapes(const std::vector<hba::kit::Shape>& shapes) override {
        shapes_.shapes = shapes;
        return true;
    }
    hba::kit::ShapeLibrary shapeLibrary() const override { return shapes_; }
    bool setShapeLibrary(const hba::kit::ShapeLibrary& library) override {
        shapes_ = library;
        return true;
    }

    bool loadFile(const std::string& path);
    void loadBank(const std::string& presetPath); // every preset in the same folder
    void play(bool on);
    void setParamLive(ParamId id, float real) { set(id, real); }
    // MIDI learn as the processor keeps it (the same controllers held back), so a script can learn one and play it.
    hba::core::MidiLearn* midiLearn() const override { return &learn_; }

  private:
    void load(const Preset& preset);

    std::unique_ptr<Engine> engine_;
    Params params_ = Params::defaults();
    ModRoutes routes_ = defaultRoutes();
    ModCurves curves_ = defaultModCurves();
    MacroNames names_ = defaultMacroNames();
    std::vector<std::string> favourites_;
    hba::kit::ShapeLibrary shapes_;
    std::vector<Preset> bank_;
    std::string name_ = "Init";
    Visuals visuals_{};
    std::vector<float> material_, left_, right_;
    std::size_t cursor_ = 0;
    double ppq_ = 0.0;
    int role_ = 1;
    bool playing_ = false;
    // As the plug-in's processor builds it (hba/host/midi_learn.h): every parameter by key, the ones the host does not
    // automate refused.
    mutable hba::core::MidiLearn learn_{[] {
                                            std::vector<std::string> keys;
                                            for (const auto& s : kParams)
                                                keys.emplace_back(s.key);
                                            return keys;
                                        }(),
                                        {hba::core::kModWheelCc, hba::core::kSlideCc},
                                        [] {
                                            std::vector<hba::core::MidiLearn::Refused> refused;
                                            for (const auto& s : kParams)
                                                if (!s.automatable)
                                                    refused.push_back({std::string(s.key), hba::core::kNotAutomated});
                                            return refused;
                                        }()};
};

} // namespace st::ui
