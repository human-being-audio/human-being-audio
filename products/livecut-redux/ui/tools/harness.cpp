// SPDX-License-Identifier: GPL-3.0-or-later
#include "harness.h"

#include "showcase_common.h"

#include <hba/host/parameters.h>
#include <lc/preset.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace lc::ui {

namespace {
constexpr double kRate = 48000.0, kBpm = 172.0;
constexpr int kFrame = 800, kBlock = 400; // 60 frames a second, in two host blocks
} // namespace

struct Harness::Head final : juce::AudioPlayHead {
    juce::Optional<PositionInfo> getPosition() const override { return info; }
    void at(double ppq, bool playing) {
        info.setIsPlaying(playing);
        info.setBpm(kBpm);
        info.setTimeSignature(TimeSignature{4, 4});
        info.setPpqPosition(ppq);
        info.setPpqPositionOfLastBarStart(std::floor(ppq / 4.0) * 4.0);
        info.setBarCount(static_cast<std::int64_t>(std::floor(ppq / 4.0)));
    }
    PositionInfo info;
};

Harness::Harness() : head_(std::make_unique<Head>()), open_(kParamCount, 0) {
    processor_ = std::make_unique<LivecutAudioProcessor>();
    processor_->setPlayConfigDetails(2, 2, kRate, kBlock);
    processor_->prepareToPlay(kRate, kBlock);
    processor_->setPlayHead(head_.get());
    inner_ = std::make_unique<livecut::PluginModel>(*processor_);
    auto pattern = hba::showcase::amenBreak(kBpm);
    pattern.bpm = kBpm;
    const auto stem = hba::showcase::renderBreakStem(pattern, 8);
    left_.resize(stem.size() / 2);
    right_.resize(stem.size() / 2);
    for (std::size_t i = 0; i < left_.size(); ++i) {
        left_[i] = stem[2 * i];
        right_[i] = stem[2 * i + 1];
    }
}

Harness::~Harness() {
    inner_.reset();
    processor_->releaseResources();
}

bool Harness::loadFile(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return false;
    std::stringstream text;
    text << file.rdbuf();
    const auto preset = parsePresetJson(text.str());
    if (!preset)
        return false;
    // Through the bank when it is a factory preset (so the library shows it as loaded), else applied as it is.
    const auto all = inner_->presets();
    for (std::size_t i = 0; i < all.size(); ++i)
        if (all[i].name == preset->name) {
            inner_->loadPreset(static_cast<int>(i));
            return true;
        }
    processor_->presets.apply(*preset);
    return true;
}

void Harness::play(int frames) {
    juce::AudioBuffer<float> buffer(2, kBlock);
    juce::MidiBuffer midi;
    const double beatsPerSample = kBpm / 60.0 / kRate;
    for (int f = 0; f < frames; ++f) {
        for (int b = 0; b < kFrame / kBlock; ++b) {
            for (int i = 0; i < kBlock; ++i) {
                const auto n = (at_ + static_cast<std::size_t>(i)) % left_.size();
                buffer.setSample(0, i, left_[n]);
                buffer.setSample(1, i, right_[n]);
            }
            head_->at(ppq_, playing_);
            midi.clear();
            processor_->processBlock(buffer, midi);
            if (playing_) {
                at_ = (at_ + kBlock) % left_.size();
                ppq_ += kBlock * beatsPerSample;
            }
        }
    }
}

void Harness::refreshVisuals() {
    play(1);
    inner_->refreshVisuals();
}

void Harness::begin(ParamId id) {
    auto& n = open_[static_cast<std::size_t>(id)];
    faults_ += n > 0 ? 1 : 0;
    ++n;
    inner_->begin(id);
}
void Harness::beginNudge(ParamId id) {
    auto& n = open_[static_cast<std::size_t>(id)];
    faults_ += n > 0 ? 1 : 0;
    ++n;
    inner_->beginNudge(id);
}
void Harness::beginJoined(ParamId id) {
    auto& n = open_[static_cast<std::size_t>(id)];
    faults_ += n > 0 ? 1 : 0;
    ++n;
    inner_->beginJoined(id);
}
void Harness::end(ParamId id) {
    auto& n = open_[static_cast<std::size_t>(id)];
    faults_ += n <= 0 ? 1 : 0;
    n = n > 0 ? n - 1 : 0;
    inner_->end(id);
}

int Harness::openGestures() const {
    int n = std::abs(matrixEdits_) + faults_ + (cutHeld_ ? 1 : 0);
    for (const int o : open_)
        n += o;
    return n;
}

void Harness::setParamLive(ParamId id, float real) {
    if (auto* p = processor_->getParameterState().getParameter(hba::host::toJuce(spec(id).key)))
        p->setValueNotifyingHost(p->convertTo0to1(real));
}

} // namespace lc::ui
