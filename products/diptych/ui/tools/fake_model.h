// SPDX-License-Identifier: AGPL-3.0-or-later
// A model with Diptych's real engine behind it, for the off-screen harness and the UI tests: while it plays,
// every frame passes a frame of the test material (tools/test_signal.h: a bass line and drums at 172 BPM, a MIDI
// note held) through the engine, so the pictures show what it plays; stopped, it passes silence. It counts host
// gestures (and open matrix edits), so a script can check none is left open.
#pragma once

#include "dp/engine.h"
#include "dp/preset.h"
#include "dp/ui/model.h"

#include <hba/core/midi_learn.h>

#include <array>
#include <memory>
#include <string>
#include <vector>

namespace dp::ui {

class FakeModel final : public Model {
  public:
    FakeModel();

    float get(ParamId id) const override { return params_[id]; }
    // Gestures are counted per parameter, as a host sees them: a second begin on an open one, or an end on a closed
    // one, is a fault the script reports.
    void begin(ParamId id) override {
        auto& n = open_[static_cast<std::size_t>(id)];
        faults_ += n > 0 ? 1 : 0;
        ++n;
    }
    void set(ParamId id, float real) override { params_.set(id, real); }
    void end(ParamId id) override {
        auto& n = open_[static_cast<std::size_t>(id)];
        faults_ += n <= 0 ? 1 : 0;
        n = n > 0 ? n - 1 : 0;
    }

    ModRoute modRoute(int slot) const override { return routes_[static_cast<std::size_t>(slot)]; }
    void setModRoute(int slot, const ModRoute& route) override { routes_[static_cast<std::size_t>(slot)] = route; }
    hba::dsp::Curve modCurve(int mod) const override { return curves_[static_cast<std::size_t>(mod)]; }
    void setModCurve(int mod, const hba::dsp::Curve& curve) override { curves_[static_cast<std::size_t>(mod)] = curve; }
    std::string macroName(int k) const override { return names_[static_cast<std::size_t>(k)]; }
    void setMacroName(int k, const std::string& name) override { names_[static_cast<std::size_t>(k)] = name; }

    const Visuals& visuals() const override { return visuals_; }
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
    void beginCurveEdit() override {}

    bool loadFile(const std::string& path);
    void loadBank(const std::string& presetPath); // every preset in the same folder
    void play(bool on);
    void setParamLive(ParamId id, float real) { set(id, real); }
    void beginMatrixEdit() override { ++matrixEdits_; }
    void endMatrixEdit() override { --matrixEdits_; }
    // MIDI learn as the processor keeps it (the same controllers held back), so a script can learn one and play it.
    hba::core::MidiLearn* midiLearn() const override { return &learn_; }
    int openGestures() const {
        int n = std::abs(matrixEdits_) + faults_;
        for (int o : open_)
            n += o;
        return n;
    }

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
    std::vector<float> material_, left_, right_, recent_;
    std::size_t cursor_ = 0;
    double ppq_ = 0.0;
    bool playing_ = false;
    std::array<int, kParamCount> open_{};
    int faults_ = 0, matrixEdits_ = 0;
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

} // namespace dp::ui
