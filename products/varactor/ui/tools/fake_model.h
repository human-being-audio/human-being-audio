// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Off-screen test & screenshot harness model backed by the real Varactor DSP engine.
#pragma once

#include "vr/engine.h"
#include "vr/preset.h"
#include "vr/ui/model.h"

#include <hba/core/preset_order.h>
#include <hba/kit/snapshot_gestures.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace vr::ui {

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

    SeqPattern sequence() const override { return sequence_; }
    std::uint64_t sequenceRevision() const override { return seqRevision_; }
    void beginSeqEdit() override { gesture(seqOpen_, true); }
    void endSeqEdit() override { gesture(seqOpen_, false); }
    void setSequence(const SeqPattern& seq) override {
        sequence_ = seq;
        ++seqRevision_;
        engine_.setSequence(sequence_);
    }

    int openGestures() const noexcept { return hba::kit::SnapshotGestures<Model>::openGestures() + (seqOpen_ ? 1 : 0); }

    std::string macroName(int k) const override {
        return (k >= 0 && k < kMacroCount) ? macroNames_[static_cast<std::size_t>(k)] : std::string();
    }
    void setMacroName(int k, const std::string& name) override {
        if (k >= 0 && k < kMacroCount)
            macroNames_[static_cast<std::size_t>(k)] = name;
    }

    void triggerPing(float strength = 1.0f) override { engine_.triggerPing(strength); }

    void play(bool on) {
        playing_ = on;
        if (on) {
            engine_.syncParams(params_);
            engine_.noteOn(48, 0.94f);
            engine_.noteOn(55, 0.86f);
            engine_.noteOn(58, 0.82f);
            engine_.triggerPing(1.0f);
        } else {
            engine_.allNotesOff();
            engine_.reset();
            visuals_ = {};
        }
    }

    // A MIDI file is ready three frames after it is asked for.
    void prepareMidi() override {
        ++midiAsked_;
        midiWait_ = 3;
    }
    bool midiReady() const override { return midiAsked_ > 0 && midiWait_ == 0; }
    void startMidiDrag() override { ++midiDrags_; }
    std::optional<float> value(const std::string& key) const {
        if (key == "midiAsked")
            return static_cast<float>(midiAsked_);
        if (key == "midiDrags")
            return static_cast<float>(midiDrags_);
        return std::nullopt;
    }

    void refreshVisuals() override {
        midiWait_ = std::max(0, midiWait_ - 1);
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

    const TelemetrySnapshot& visuals() const override { return visuals_; }

    void setTouchPlay(bool active, int midiNote, int chordMode = 0) override {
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
        static constexpr std::array<std::string_view, 9> kCategories{
            "Init", "Acid Seq", "Arp & Rave", "Techno", "West Coast", "Bass", "Leads", "IDM", "Pads & Chords",
        };
        using BankOrder = hba::core::CategoryOrder<kCategories, hba::core::PresetOrder::byFile>;
        auto loaded = hba::core::snapshotBank<BankOrder>(anyPresetPath, &parsePreset);
        if (!loaded.empty())
            bank_ = std::move(loaded);
    }

  private:
    void applyPreset(const Preset& p) {
        params_ = p.params;
        routes_ = p.routes;
        curves_ = p.curves;
        sequence_ = p.sequence;
        ++seqRevision_;
        macroNames_ = p.macroNames;
        presetName_ = p.name;
        engine_.setRoutes(routes_);
        engine_.setModCurves(curves_);
        engine_.setSequence(sequence_);
        invalidateRest();
    }

    Engine engine_;
    Params params_{};
    ModRoutes routes_{};
    ModCurves curves_ = defaultModCurves();
    SeqPattern sequence_ = defaultSeqPattern();
    std::uint64_t seqRevision_ = 1;
    bool seqOpen_ = false;
    MacroNames macroNames_ = defaultMacroNames();
    TelemetrySnapshot visuals_{};
    std::string presetName_{"Init"};
    std::vector<Preset> bank_;
    int currentIdx_ = 0;
    bool playing_ = false;
    bool mpeOn_ = false;
    int renderQ_ = 0;
    int midiAsked_ = 0, midiDrags_ = 0, midiWait_ = 0;
    double ppq_ = 0.0;
};

} // namespace vr::ui
