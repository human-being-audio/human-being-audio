// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "tl/engine.h"
#include "tl/preset.h"
#include "tl/ui/model.h"

#include <hba/core/midi_learn.h>
#include <hba/kit/snapshot_gestures.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace tl::ui {

class FakeModel final : public hba::kit::SnapshotGestures<Model> {
  public:
    FakeModel();
    hba::core::DepthControls* automation = nullptr;
    hba::core::DepthControls* depthControls() const override { return automation; }
    ~FakeModel() override;

    float get(ParamId id) const override { return params_[id]; }
    void set(ParamId id, float real) override { params_.set(id, real); }
    void setParamLive(ParamId id, float real) { set(id, real); }

    ModRoute modRoute(int slot) const override { return routes_[static_cast<std::size_t>(slot)]; }
    void setModRoute(int slot, const ModRoute& route) override { routes_[static_cast<std::size_t>(slot)] = route; }
    hba::dsp::Curve modCurve(int mod) const override { return curves_[static_cast<std::size_t>(mod)]; }
    void setModCurve(int mod, const hba::dsp::Curve& curve) override { curves_[static_cast<std::size_t>(mod)] = curve; }
    std::string macroName(int k) const override { return names_[static_cast<std::size_t>(k)]; }
    void setMacroName(int k, const std::string& name) override { names_[static_cast<std::size_t>(k)] = name; }

    bool slotEditing() const override { return slotOpen_; }
    void beginSlotEdit() override { gesture(slotOpen_, true); }
    void endSlotEdit() override { gesture(slotOpen_, false); }
    int openGestures() const noexcept { return SnapshotGestures::openGestures() + (slotOpen_ ? 1 : 0); }

    SlotData slotData(int index) const override {
        return slots_[static_cast<std::size_t>(std::clamp(index, 0, kSlotCount - 1))];
    }
    void setSlotData(int index, const SlotData& data) override {
        slots_[static_cast<std::size_t>(std::clamp(index, 0, kSlotCount - 1))] = data;
        ++slotsRev_;
    }
    void setSlotBank(const SlotBank& bank) override {
        slots_ = bank;
        ++slotsRev_;
    }
    std::uint64_t slotsRevision() const override { return slotsRev_; }
    void pressStagePad(int slot, bool down) override { engine_->setStagePad(slot, down); }

    const Visuals& visuals() const override { return visuals_; }
    void refreshVisuals() override;

    std::string presetName() const override { return name_; }
    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;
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
    void loadBank(const std::string& presetPath);
    void play(bool on);
    hba::core::MidiLearn* midiLearn() const override { return &learn_; }

  private:
    void prime();
    void load(const Preset& preset);

    struct Analyzer;
    std::unique_ptr<Analyzer> analyzer_;
    std::unique_ptr<Engine> engine_;
    Params params_ = Params::defaults();
    ModRoutes routes_ = defaultRoutes();
    ModCurves curves_ = defaultModCurves();
    MacroNames names_ = defaultMacroNames();
    SlotBank slots_ = defaultSlotBank();
    std::uint64_t slotsRev_ = 1;
    bool slotOpen_ = false;
    std::vector<std::string> favourites_;
    hba::kit::ShapeLibrary shapes_;
    std::vector<Preset> bank_;
    std::string name_ = "Init";
    Visuals visuals_{};
    std::vector<float> material_, left_, right_;
    std::size_t cursor_ = 0;
    double ppq_ = 0.0;
    bool playing_ = false;
    mutable hba::core::MidiLearn learn_{[] {
                                            std::vector<std::string> keys;
                                            for (const auto& s : kParams)
                                                keys.emplace_back(s.key);
                                            return keys;
                                        }(),
                                        {hba::core::kModWheelCc, hba::core::kSlideCc},
                                        [] {
                                            std::vector<hba::core::MidiLearn::Refused> off;
                                            for (const auto& s : kParams)
                                                if (!s.automatable)
                                                    off.push_back(
                                                        {std::string(s.key), "your host does not automate it"});
                                            return off;
                                        }()};
};

} // namespace tl::ui
