// SPDX-License-Identifier: AGPL-3.0-or-later
// Off-screen test & screenshot harness model backed by the real Soliton DSP engine.
#pragma once

#include "so/engine.h"
#include "so/preset.h"
#include "so/ui/model.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace so::ui {

class FakeModel final : public Model {
  public:
    FakeModel() {
        engine_.prepare(48000.0, 256);
        Preset init;
        bank_.push_back(init);
        applyPreset(init);
        mpe = [this] { return mpeOn_; };
        setMpe = [this](bool on) { mpeOn_ = on; };
        renderQuality = [this] { return renderQ_; };
        setRenderQuality = [this](int step) { renderQ_ = step; };
    }

    float get(ParamId id) const override { return params_[id]; }
    void begin(ParamId) override { ++openGestures_; }
    void beginJoined(ParamId) override { ++openGestures_; }
    void set(ParamId id, float real) override {
        params_[id] = clampValue(spec(id), real);
        invalidateRest();
    }
    void end(ParamId) override { openGestures_ = std::max(0, openGestures_ - 1); }

    void setParamLive(ParamId id, float real) {
        params_[id] = clampValue(spec(id), real);
        invalidateRest();
    }

    ModRoute modRoute(int slot) const override {
        return (slot >= 0 && slot < kModSlotCount) ? routes_[static_cast<std::size_t>(slot)] : ModRoute{};
    }
    void beginMatrixEdit() override { ++openGestures_; }
    void endMatrixEdit() override { openGestures_ = std::max(0, openGestures_ - 1); }
    void setModRoute(int slot, const ModRoute& route) override {
        if (slot >= 0 && slot < kModSlotCount) {
            routes_[static_cast<std::size_t>(slot)] = route;
            engine_.setRoutes(routes_);
            invalidateRest();
        }
    }

    hba::dsp::Curve modCurve(int mod) const override {
        return (mod >= 0 && mod < kModCount) ? curves_[static_cast<std::size_t>(mod)] : hba::dsp::Curve{};
    }
    void setModCurve(int mod, const hba::dsp::Curve& curve) override {
        if (mod >= 0 && mod < kModCount) {
            curves_[static_cast<std::size_t>(mod)] = curve;
            engine_.setModCurves(curves_);
        }
    }

    std::string macroName(int k) const override {
        return (k >= 0 && k < kMacroCount) ? macroNames_[static_cast<std::size_t>(k)] : std::string();
    }
    void setMacroName(int k, const std::string& name) override {
        if (k >= 0 && k < kMacroCount)
            macroNames_[static_cast<std::size_t>(k)] = name;
    }

    void play(bool on) {
        playing_ = on;
        if (on) {
            engine_.setVoicing(static_cast<VoiceMode>(params_.choice(ParamId::voiceMode)),
                               static_cast<GlideMode>(params_.choice(ParamId::glideMode)));
            engine_.prepareInput(params_, {120., ppq_, true});
            engine_.noteOn(48, 0.86f);
            if (params_.choice(ParamId::voiceMode) != static_cast<int>(VoiceMode::poly))
                return;
            engine_.noteOn(55, 0.80f);
            engine_.noteOn(59, 0.78f);
            engine_.noteOn(62, 0.76f);
        } else {
            engine_.allNotesOff();
            engine_.reset();
            visuals_ = {};
        }
    }

    void refreshVisuals() override {
        // The engine runs while the script's chord or the stage's own touch sounds, and on through the release.
        if (!playing_ && !touching_ && !visuals_.active)
            return;
        std::array<float, 256> bL{}, bR{};
        const Expression expr{};
        for (int b = 0; b < 3; ++b) {
            engine_.process(params_, {120.0, ppq_, true}, expr, bL.data(), bR.data(), 256);
            ppq_ += (120.0 / 60.0 / 48000.0) * 256.0;
        }
        visuals_ = engine_.telemetry();
        invalidateRest();
    }

    const TelemetrySnapshot& visuals() const override { return visuals_; }

    Audition audition{};
    void selectAudition(Audition next) override { audition = next; }
    void setTouchPlay(bool active, int midiNote, int chordMode = 0) override {
        touching_ = active;
        engine_.setTouchPlayState(active, midiNote, chordMode);
    }

    std::string presetName() const override { return presetName_; }
    std::vector<PresetInfo> presets() const override {
        std::vector<PresetInfo> out;
        for (const auto& p : bank_)
            out.push_back({p.name, p.category});
        return out;
    }
    void loadPreset(int index) override {
        if (index >= 0 && index < static_cast<int>(bank_.size())) {
            currentIdx_ = index;
            applyPreset(bank_[static_cast<std::size_t>(index)]);
        }
    }
    void stepPreset(int delta) override {
        if (bank_.empty())
            return;
        const int n = static_cast<int>(bank_.size());
        loadPreset((currentIdx_ + delta % n + n) % n);
    }
    void savePreset() override {}

    bool loadFile(const std::string& path) {
        std::ifstream in(path);
        if (!in)
            return false;
        std::ostringstream ss;
        ss << in.rdbuf();
        auto parsed = parsePreset(ss.str());
        if (!parsed)
            return false;
        applyPreset(*parsed);
        return true;
    }

    void loadBank(const std::string& anyPresetPath) {
        namespace fs = std::filesystem;
        const fs::path dir = fs::path(anyPresetPath).parent_path();
        if (!fs::is_directory(dir))
            return;
        std::vector<fs::path> files;
        for (const auto& entry : fs::directory_iterator(dir))
            if (entry.path().extension() == ".json")
                files.push_back(entry.path());
        std::sort(files.begin(), files.end());
        std::vector<Preset> loaded;
        for (const auto& f : files) {
            std::ifstream in(f);
            std::ostringstream ss;
            ss << in.rdbuf();
            if (auto p = parsePreset(ss.str()))
                loaded.push_back(std::move(*p));
        }
        if (!loaded.empty())
            bank_ = std::move(loaded);
    }

    ImagePtr image() const override { return image_; }
    void clearImage() override {
        image_.reset();
        engine_.setImage(nullptr);
    }
    void chooseImage() override {}
    std::string importStatus() const override { return {}; }
    bool dropping() const override { return false; }
    int openGestures() const { return openGestures_; }

  private:
    void applyPreset(const Preset& p) {
        image_ = p.image;
        engine_.setImage(image_.get());
        params_ = p.params;
        routes_ = p.routes;
        curves_ = p.curves;
        macroNames_ = p.macroNames;
        presetName_ = p.name;
        engine_.setRoutes(routes_);
        engine_.setModCurves(curves_);
        invalidateRest();
    }

    ImagePtr image_;
    Engine engine_;
    Params params_{};
    ModRoutes routes_{};
    ModCurves curves_ = defaultModCurves();
    MacroNames macroNames_ = defaultMacroNames();
    TelemetrySnapshot visuals_{};
    std::string presetName_{"Init"};
    std::vector<Preset> bank_;
    int currentIdx_ = 0;
    int openGestures_ = 0;
    bool playing_ = false;
    bool touching_ = false;
    bool mpeOn_ = false;
    int renderQ_ = 0;
    double ppq_ = 0.0;
};

} // namespace so::ui
