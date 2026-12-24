// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "vl/engine.h"
#include "vl/preset.h"
#include "vl/ui/editor.h"

#include <hba/kit/script.h>
#include <hba/kit/snapshot_gestures.h>
#include <hba/kit/snapshot_main.h>

#include <array>
#include <cmath>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <thread>
#include <vector>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {
class SnapshotModel final : public hba::kit::SnapshotGestures<vl::ui::Model, vl::ParamId> {
  public:
    SnapshotModel() {
        // What the processor keeps: an on-render step and MPE in the session.
        renderQuality = [this] { return renderStep_; };
        setRenderQuality = [this](int step) { renderStep_ = step; };
        mpe = [this] { return mpe_; };
        setMpe = [this](bool on) { mpe_ = on; };
        tuning.label = [] { return std::string("12-TET"); };
        tuning.status = [] { return std::string("MTS-ESP: No master (12-TET)"); };
        tuning.hasCustom = [] { return false; };
        tuning.mtsOnline = [] { return false; };
        render();
    }

    void loadPresetFile(const std::string& path) {
        std::ifstream f(path);
        std::ostringstream ss;
        ss << f.rdbuf();
        if (auto p = vl::parsePreset(ss.str())) {
            params_ = p->params;
            curves_ = p->curves;
            name_ = p->name;
            matrix_ = p->modMatrix;
            macroNames_ = p->macroNames;
            render();
        }
    }

    // Holds a chord long enough for the editor's stage taps and telemetry to fill.
    void render() {
        engine_ = std::make_unique<vl::Engine>();
        importTicks_ = 0;
        engine_->prepare(48000.0, 256, 2);
        engine_->setCustomLfoCurves(curves_);
        float wake = 0.0f;
        engine_->stageScope().read(vl::StageTap::output, &wake,
                                   1); // the engine feeds the taps only once something reads them
        if (!silent_) {
            engine_->noteOn(39, 0.9f);
            engine_->noteOn(51, 0.85f);
        }
        std::vector<float> l(256, 0.0f), r(256, 0.0f);
        vl::Transport tr{};
        for (int i = 0; i < 60; ++i)
            engine_->process(params_, tr, l.data(), r.data(), 256);
        vis_ = engine_->telemetry();
    }

    void setSilent(bool silent) {
        silent_ = silent;
        render();
    }

    void setParam(vl::ParamId id, float real) {
        params_[id] = vl::clampValue(vl::spec(id), real);
        render();
    }

    // Keep audio flowing between UI ticks, as a host would: the bench fades when the taps stop.
    void refreshVisuals() override {
        if (!engine_)
            return;
        // Osc 1's User WAV bank gets a table half a second after it is chosen: an import that lands while the editor
        // shows, with no parameter moving.
        if (params_.choice(vl::ParamId::osc1Wave) == 16 && !engine_->hasUserWavetable() && ++importTicks_ == 30)
            importTable();
        std::array<float, 256> l{}, r{};
        vl::Transport tr{};
        for (int i = 0; i < 3; ++i)
            engine_->process(params_, tr, l.data(), r.data(), static_cast<int>(l.size()));
        vis_ = engine_->telemetry();
    }

    const vl::StageScope* stageScope() const override { return engine_ ? &engine_->stageScope() : nullptr; }
    double sampleRate() const override { return 48000.0; }
    void setTouchPlay(bool active, int midiNote, int chordMode = 0) override {
        if (engine_)
            engine_->setTouchPlayState(active, midiNote, chordMode);
    }

    float get(vl::ParamId id) const override { return params_[id]; }
    void set(vl::ParamId id, float real) override { params_[id] = vl::clampValue(vl::spec(id), real); }
    void setParamLive(vl::ParamId id, float real) { params_[id] = vl::clampValue(vl::spec(id), real); }
    void note(bool on) {
        if (!engine_)
            return;
        if (on) {
            engine_->noteOn(39, 0.9f);
            engine_->noteOn(51, 0.85f);
        } else {
            engine_->allNotesOff();
        }
    }
    const vl::TelemetrySnapshot& visuals() override { return vis_; }
    std::string presetName() const override { return name_; }
    std::vector<vl::ui::PresetInfo> presets() const override {
        std::vector<vl::ui::PresetInfo> out;
        for (const auto& p : bank_)
            out.push_back({p.name, p.category});
        if (out.empty())
            out.push_back({name_, "Leads"});
        return out;
    }
    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override {
        if (index < 0 || index >= static_cast<int>(bank_.size()))
            return false;
        vl::ui::printPreset(bank_[static_cast<std::size_t>(index)], key, job);
        return true;
    }
    // Loads every preset beside the given one, so the library has a real bank to show.
    void loadBank(const std::string& presetPath) {
        namespace fs = std::filesystem;
        std::vector<fs::path> files;
        auto dir = fs::path(presetPath).parent_path();
        if (dir.empty())
            dir = ".";
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator(dir, ec)) {
            if (entry.path().extension() == ".json")
                files.push_back(entry.path());
        }
        std::sort(files.begin(), files.end());
        for (const auto& file : files) {
            std::ifstream f(file);
            std::ostringstream ss;
            ss << f.rdbuf();
            if (auto p = vl::parsePreset(ss.str()))
                bank_.push_back(*p);
        }
    }
    void loadPreset(int index) override {
        if (index < 0 || index >= static_cast<int>(bank_.size()))
            return;
        const auto& p = bank_[static_cast<std::size_t>(index)];
        params_ = p.params;
        curves_ = p.curves;
        name_ = p.name;
        macroNames_ = p.macroNames;
        matrix_ = p.modMatrix;
        if (engine_)
            engine_->setCustomLfoCurves(curves_);
    }
    void stepPreset(int) override {}
    void savePreset() override {}

    hba::dsp::Curve customLfoCurve(int lane) const override {
        return curves_[static_cast<std::size_t>(std::clamp(lane, 0, vl::kLfoLaneCount - 1))];
    }

    void setCustomLfoCurve(int lane, const hba::dsp::Curve& curve) override {
        curves_[static_cast<std::size_t>(std::clamp(lane, 0, vl::kLfoLaneCount - 1))] = curve;
        if (engine_)
            engine_->setCustomLfoCurves(curves_);
    }

    std::string macroName(int k) const override {
        return k >= 0 && k < vl::kMacroCount ? macroNames_[static_cast<std::size_t>(k)] : std::string();
    }
    void setMacroName(int k, const std::string& name) override {
        if (k >= 0 && k < vl::kMacroCount)
            macroNames_[static_cast<std::size_t>(k)] = name;
    }
    std::vector<std::string> favourites() const override { return favourites_; }
    bool setFavourites(const std::vector<std::string>& names) override {
        favourites_ = names;
        return true;
    }

    std::vector<hba::kit::Shape> userShapes() const override { return shapes_; }
    bool setUserShapes(const std::vector<hba::kit::Shape>& shapes) override {
        shapes_ = shapes;
        return true;
    }
    hba::kit::ShapeLibrary shapeLibrary() const override { return {shapes_, shapeFavourites_}; }
    bool setShapeLibrary(const hba::kit::ShapeLibrary& library) override {
        shapes_ = library.shapes;
        shapeFavourites_ = library.favourites;
        return true;
    }

    // The matrix is held here only so its editor can be exercised; the snapshot engine ignores it.
    vl::ModSlot modSlot(int index) const override {
        return matrix_[static_cast<std::size_t>(std::clamp(index, 0, vl::kModSlotCount - 1))];
    }
    void setModSlot(int index, const vl::ModSlot& slot) override {
        if (index >= 0 && index < vl::kModSlotCount)
            matrix_[static_cast<std::size_t>(index)] = slot;
    }

  private:
    // Every cycle is one turn of a sine in its first eighth and silence for the rest, as no factory bank has.
    void importTable() {
        constexpr std::size_t kFrames = 32, kSize = 512;
        std::vector<float> table(kFrames * kSize, 0.0f);
        for (std::size_t i = 0; i < table.size(); ++i)
            if (const auto at = i % kSize; at < kSize / 8)
                table[i] = static_cast<float>(
                    std::sin(hba::dsp::kTwoPi * 8.0 * static_cast<double>(at) / static_cast<double>(kSize)));
        engine_->loadUserWavetable(table.data(), table.size(), true);
    }

    vl::Params params_{};
    int importTicks_ = 0;
    vl::ModMatrix matrix_ = vl::defaultModMatrix();
    std::vector<hba::kit::Shape> shapes_;
    vl::MacroNames macroNames_{};
    std::vector<std::string> favourites_, shapeFavourites_;
    vl::LfoCurves curves_ = vl::defaultLfoCurves();
    vl::TelemetrySnapshot vis_{};
    std::unique_ptr<vl::Engine> engine_;
    bool silent_ = false;
    int renderStep_ = -1;
    bool mpe_ = false;
    std::vector<vl::Preset> bank_;
    std::string name_ = "Saw Stack Cathedral";
};
} // namespace

// Script mode: vl-ui-snapshot --script <file> [preset.json]. The language is the kit's (hba/kit/script.h).
int runScript(const std::string& scriptPath, SnapshotModel& model, bool saveShots, float displayScale) {
    std::ifstream in(scriptPath);
    if (!in) {
        std::cerr << "vl-ui-snapshot: failed to open script '" << scriptPath << "'\n";
        return 2;
    }
    vl::ui::Editor editor(model, [] {});
    editor.shell().setDisplayScale(displayScale);
    editor.shell().openOffscreen(vl::ui::kDefaultWidth, vl::ui::kDefaultHeight);
    editor.shell().advance(30);
    hba::kit::ScriptHooks hooks;
    hooks.focus = [&editor](int page, int tab) { editor.setFocus(page, tab); };
    hooks.note = [&model](bool on) { model.note(on); };
    hooks.setParam = [&model](int id, float v) { model.setParamLive(static_cast<vl::ParamId>(id), v); };
    hooks.openGestures = [&model] { return model.openGestures(); };
    hooks.value = [&model](const std::string& key) -> std::optional<float> {
        if (key == "sounding")
            return model.sounding() ? 1.0f : 0.0f;
        return std::nullopt;
    };
    hooks.saveShots = saveShots;
    return hba::kit::runScript(in, editor.shell(), model, hooks, scriptPath.c_str());
}

// vl-ui-snapshot <out.png> [preset.json] [focus 0..6] [tab] [route 0..3] [satPost 0|1] [silent 0|1] [width height]
// Either form takes --display-scale S, the kit harness's (hba/kit/snapshot_main.h).
int main(int argc, char** argv) {
    const std::optional<float> displayScale = hba::kit::takeDisplayScale(argc, argv, "vl-ui-snapshot");
    if (!displayScale)
        return 2;
    const std::string out = argc > 1 ? argv[1] : "hba-2x9-snapshot.png";
    SnapshotModel model;
    if (out == "--script" && argc > 2) {
        // vl-ui-snapshot --script FILE [--no-shots] [preset.json]
        int at = 3;
        const bool saveShots = !(argc > at && std::string(argv[at]) == "--no-shots");
        if (!saveShots)
            ++at;
        if (argc > at) {
            model.loadPresetFile(argv[at]);
            model.loadBank(argv[at]);
        }
        return runScript(argv[2], model, saveShots, *displayScale);
    }
    if (out.starts_with('-')) { // --help, say, which would be written as a picture of that name
        std::fprintf(stderr, "usage: vl-ui-snapshot <out.png> [preset.json|-] [focus] [tab] [route] [satPost] [silent] "
                             "[width height] [--display-scale S]\n"
                             "       vl-ui-snapshot --script FILE [--no-shots] [preset.json] [--display-scale S]\n");
        return 2;
    }
    if (argc > 2 && std::string(argv[2]) != "-")
        model.loadPresetFile(argv[2]);
    if (argc > 2 && std::string(argv[2]) != "-")
        model.loadBank(argv[2]);
    if (argc > 5)
        model.setParam(vl::ParamId::filterRouting, static_cast<float>(std::atoi(argv[5])));
    if (argc > 6)
        model.setParam(vl::ParamId::satPost, static_cast<float>(std::atoi(argv[6])));
    if (argc > 7 && std::atoi(argv[7]) != 0)
        model.setSilent(true);
    vl::ui::Editor editor(model, [] {});
    if (argc > 3)
        editor.setFocus(std::atoi(argv[3]), argc > 4 ? std::atoi(argv[4]) : 0);
    const int width = argc > 8 ? std::atoi(argv[8]) : vl::ui::kDefaultWidth;
    const int height = argc > 9 ? std::atoi(argv[9]) : vl::ui::kDefaultHeight;
    editor.shell().setDisplayScale(*displayScale);
    editor.renderToPng(out, width, height);
    std::cout << "Saved " << out << "\n";
    return 0;
}
