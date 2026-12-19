// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Off-screen test & screenshot harness model backed by the real Sistrum DSP engine.
#pragma once

#include "ss/engine.h"
#include "ss/preset.h"
#include "ss/ui/model.h"

#include <hba/core/preset_order.h>
#include <hba/kit/snapshot_gestures.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace ss::ui {

class FakeModel final : public hba::kit::SnapshotGestures<Model> {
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
    void set(ParamId id, float real) override {
        params_[id] = clampValue(specOf(id), real);
        invalidateRest();
    }
    void setParamLive(ParamId id, float real) { set(id, real); }

    ModRoute modRoute(int slot) const override {
        return (slot >= 0 && slot < kModSlotCount) ? routes_[static_cast<std::size_t>(slot)] : ModRoute{};
    }
    void setModRoute(int slot, const ModRoute& route) override {
        if (slot >= 0 && slot < kModSlotCount) {
            routes_[static_cast<std::size_t>(slot)] = route;
            engine_.setModRoutes(routes_);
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

    GroovePattern groove() const override { return groove_; }
    std::uint64_t grooveRevision() const override { return grooveRev_; }
    void beginGrooveEdit() override { gesture(grooveOpen_, true); }
    void endGrooveEdit() override { gesture(grooveOpen_, false); }
    void setGroove(const GroovePattern& pattern) override {
        groove_ = pattern;
        ++grooveRev_;
        engine_.setGroove(groove_);
    }
    bool grooveLocked() const override { return grooveLocked_; }
    void setGrooveLocked(bool locked) override { grooveLocked_ = locked; }

    int openGestures() const noexcept {
        return hba::kit::SnapshotGestures<Model>::openGestures() + (grooveOpen_ ? 1 : 0);
    }

    std::string macroName(int k) const override {
        return (k >= 0 && k < kMacroCount) ? macroNames_[static_cast<std::size_t>(k)] : std::string();
    }
    void setMacroName(int k, const std::string& name) override {
        if (k >= 0 && k < kMacroCount)
            macroNames_[static_cast<std::size_t>(k)] = name;
    }

    void triggerHit(int lane = 0, float velocity = 0.90f, float openOverride = -1.0f) override {
        engine_.syncParams(params_);
        engine_.triggerHit(lane, velocity, openOverride);
    }

    void triggerPedalChick(float velocity = 0.88f) override {
        engine_.syncParams(params_);
        engine_.triggerPedalChick(velocity);
    }

    void setTouchPlay(bool active, float strikePos = 0.58f, float clutchOpen = 0.18f) override {
        engine_.syncParams(params_);
        engine_.setTouchPlayState(active, strikePos, clutchOpen);
    }

    void play(bool on) {
        playing_ = on;
        if (on) {
            engine_.syncParams(params_);
            engine_.noteOn(46, 0.92f);
            engine_.triggerHit(1, 0.85f);
            engine_.triggerHit(2, 0.78f, 0.72f);
        } else {
            engine_.allNotesOff();
            engine_.reset();
            visuals_ = {};
        }
    }

    void refreshVisuals() override {
        if (!playing_)
            return;
        std::array<float, 256> bL{}, bR{};
        const Expression expr{};
        for (int b = 0; b < 4; ++b) {
            engine_.process(params_, {132.0, ppq_, true}, expr, bL.data(), bR.data(), 256);
            ppq_ += (132.0 / 60.0 / 48000.0) * 256.0;
        }
        visuals_ = engine_.telemetry();
        invalidateRest();
    }

    const Telemetry& visuals() const override { return visuals_; }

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
        static constexpr std::array<std::string_view, 11> kCategories{
            "Init",         "Closed Hats",  "Open & Pedal",  "Cymbals & Rides",  "Shakers & Cabasa", "UKG Top-Loops",
            "Techno Loops", "DnB & Jungle", "House Grooves", "Industrial Metal", "MPE Kits",
        };
        using BankOrder = hba::core::CategoryOrder<kCategories, hba::core::PresetOrder::byFile>;
        auto loaded = hba::core::snapshotBank<BankOrder>(anyPresetPath, &parsePreset);
        if (!loaded.empty())
            bank_ = std::move(loaded);
    }

  private:
    void applyPreset(const Preset& p) {
        presetName_ = p.name;
        if (grooveLocked_) {
            for (std::size_t i = 0; i < kParamCount; ++i) {
                const auto id = static_cast<ParamId>(i);
                if (!isGrooveParam(id))
                    params_[id] = p.params[id];
            }
        } else {
            params_ = p.params;
            groove_ = p.groove;
            ++grooveRev_;
        }
        routes_ = p.routes;
        curves_ = p.curves;
        macroNames_ = p.macroNames;
        engine_.setModRoutes(routes_);
        engine_.setModCurves(curves_);
        engine_.setGroove(groove_);
        engine_.syncParams(params_);
        invalidateRest();
    }

    Engine engine_;
    Params params_{};
    ModRoutes routes_{};
    ModCurves curves_{};
    GroovePattern groove_{};
    std::uint64_t grooveRev_ = 0;
    bool grooveOpen_ = false;
    bool grooveLocked_ = false;
    std::array<std::string, kMacroCount> macroNames_{"Clutch", "Shimmer", "Metal", "Crunch",
                                                     "Shaker", "Punch",   "Room",  "Swing"};
    std::string presetName_ = "Init";
    std::vector<Preset> bank_;
    int currentIdx_ = 0;
    bool playing_ = false;
    double ppq_ = 0.0;
    Telemetry visuals_{};
    bool mpeOn_ = false;
    int renderQ_ = 0;
};

} // namespace ss::ui
