// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "ln/preset.h"
#include "ln/ui/model.h"

#include <hba/kit/snapshot_gestures.h>

#include <optional>
#include <string>
#include <vector>

namespace ln::ui {

class FakeModel final : public hba::kit::SnapshotGestures<Model> {
  public:
    explicit FakeModel(double time = 1.25);

    float get(ParamId id) const override { return (printHolds(id) ? edited() : live_).params[id]; }
    void set(ParamId id, float real) override {
        edit(printHolds(id), [&](Patch& patch) { patch.params[id] = clampValue(spec(id), real); });
    }

    ModRoute modRoute(int slot) const override { return edited().routes[static_cast<std::size_t>(slot)]; }
    void setModRoute(int slot, const ModRoute& route) override {
        edit(true, [&](Patch& patch) { patch.routes[static_cast<std::size_t>(slot)] = route; });
    }
    Curve modCurve(int mod) const override { return edited().curves[static_cast<std::size_t>(mod)]; }
    void setModCurve(int mod, const Curve& curve) override {
        edit(true, [&](Patch& patch) { patch.curves[static_cast<std::size_t>(mod)] = curve; });
    }

    std::string macroName(int k) const override { return edited().macroNames[static_cast<std::size_t>(k)]; }
    void setMacroName(int k, const std::string& name) override {
        edit(true, [&](Patch& patch) { patch.macroNames[static_cast<std::size_t>(k)] = name; });
    }
    bool inPlay(int id) const override {
        return open_ == 0 || printHears(static_cast<ParamId>(id), open_ == 2 ? PrintKind::first : PrintKind::stacked);
    }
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

    const Visuals& visuals() override { return visuals_; }
    void refreshVisuals() override {
        time_ += 1.0 / 60.0;
        compute();
    }

    std::string presetName() const override { return name_; }
    std::vector<PresetInfo> presets() const override;
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override {}

    PrintState printState() const override {
        return rendering_ > 0 ? PrintState::printing : tiles_.empty() ? PrintState::idle : PrintState::ready;
    }
    std::uint64_t printRevision() const override { return printRevision_; }
    std::string printLabel() const override;
    std::array<float, PrintBuffer::kWaveformPoints> printPeaks() const override;
    bool canStepBackPrint() const override { return prints_.size() > 1; }
    bool canStackPrint() const override { return prints_.size() < static_cast<std::size_t>(kMaxPresetPrints); }
    void triggerPrint(bool stackGeneration) override;
    void stepBackPrint() override;
    void clearPrint() override;
    void loadAudioFile() override;
    const std::vector<PrintTile>& prints() const override { return tiles_; }
    int openPrint() const override { return open_; }
    void setOpenPrint(int generation) override;
    bool printSolo() const override { return solo_; }
    void setPrintSolo(bool on) override { solo_ = on && open_ > 0; }

    ResampleState resampleState() const override { return resampleState_; }
    void resample() override {
        resampleState_ = ResampleState::ready;
        resampleNote_ = visuals_.note;
        ++bounces_;
    }
    int resampleNote() const override { return resampleNote_; }
    void dragResampledFile() override { ++wavDrags_; }
    int bounces() const { return bounces_; }
    int wavDrags() const { return wavDrags_; }

    void load(const Preset& preset);
    bool loadFile(const std::string& path);
    void loadBank(const std::string& presetPath);
    void note(bool on) { gate_ = on; }
    void setParamLive(ParamId id, float real) { live_.params[id] = clampValue(spec(id), real); }
    void setAudition(bool down) override { gesture(auditioning_, down); }
    int openGestures() const { return SnapshotGestures::openGestures() + auditioning_; }

  private:
    // A print as the plug-in keeps it, without its sound: none of a recipe for an import.
    struct Made {
        std::optional<PrintRecipe> recipe;
    };

    void compute();
    void remake(std::size_t from = 0);
    void remakeDone();
    const Patch& edited() const { return open_ > 0 ? *prints_[static_cast<std::size_t>(open_ - 2)].recipe : live_; }
    template <class Change> void edit(bool held, const Change& change) {
        if (open_ == 0 || !held)
            return change(live_);
        change(*prints_[static_cast<std::size_t>(open_ - 2)].recipe);
        remake(static_cast<std::size_t>(open_ - 2));
    }

    Patch live_;
    std::vector<std::string> favourites_;
    hba::kit::ShapeLibrary shapes_;
    std::vector<Preset> bank_;
    std::string name_ = "Velvet Analog Reese";
    Visuals visuals_{};
    double time_ = 0.0;
    bool gate_ = true;

    std::vector<Made> prints_;
    std::vector<PrintTile> tiles_;
    std::uint64_t printRevision_ = 1;
    int open_ = 0;
    int rendering_ = 0; // frames until the prints are made
    bool solo_ = false;
    ResampleState resampleState_ = ResampleState::idle;
    int resampleNote_ = -1, bounces_ = 0, wavDrags_ = 0;

    bool auditioning_ = false;
    int renderStep_ = -1;
    bool mpe_ = false;
};

} // namespace ln::ui
