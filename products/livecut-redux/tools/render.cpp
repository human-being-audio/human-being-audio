// SPDX-License-Identifier: GPL-3.0-or-later
// lc-render: a preset cut by the real processor, off line. The input is the showcase's synthetic break
// (factory/showcase: amen, steppers or halftime) at the render's tempo; the host's transport runs from bar 0; Play
// is Always (and Cut held), so it cuts from the first bar. The output is aligned to the input (the processor's
// latency, Studio's look-ahead and the spectral engine's delay, is taken off) and written as 32-bit float stereo.
//
//   lc-render --preset P.json --out W.wav [--bars 8] [--bpm 172] [--loop amen|steps|half] [--sr 48000]
//
// It reads every parameter the preset carries (macro1..8 among them), its routes, curves and macro names: the macro
// audit (.claude/skills/hba-preset-macros/scripts/macro_audit.py --params-key params) renders with it.
#include "PluginProcessor.h"
#include "showcase_common.h"

#include <hba/core/wav.h>
#include <hba/host/parameters.h>
#include <juce_events/juce_events.h>
#include <lc/preset.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct Options {
    std::string preset, out, loop = "amen";
    int bars = 8;
    double bpm = 172.0, sampleRate = 48000.0;
};

int usage() {
    std::cerr << "usage: lc-render --preset P.json --out W.wav [--bars 8] [--bpm 172] [--loop amen|steps|half] "
                 "[--sr 48000]\n";
    return 2;
}

bool parse(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (i + 1 >= argc)
            return false;
        const std::string value = argv[++i];
        if (arg == "--preset")
            o.preset = value;
        else if (arg == "--out")
            o.out = value;
        else if (arg == "--bars")
            o.bars = std::stoi(value);
        else if (arg == "--bpm")
            o.bpm = std::stod(value);
        else if (arg == "--loop")
            o.loop = value;
        else if (arg == "--sr")
            o.sampleRate = std::stod(value);
        else
            return false;
    }
    return !o.preset.empty() && !o.out.empty() && o.bars > 0 && o.bpm > 20.0 && o.bpm < 400.0 &&
           o.sampleRate >= 8000.0 && (o.loop == "amen" || o.loop == "steps" || o.loop == "half");
}

// The break as stereo at the render's rate: the showcase renders it at 48 kHz, so another rate reads it linearly.
std::vector<float> breakAt(const Options& o, int bars, std::vector<float>& right) {
    auto pattern = o.loop == "steps"  ? hba::showcase::stepperBreak(o.bpm)
                   : o.loop == "half" ? hba::showcase::halftimeBreak(o.bpm)
                                      : hba::showcase::amenBreak(o.bpm);
    pattern.bpm = o.bpm;
    const auto stem = hba::showcase::renderBreakStem(pattern, bars);
    const auto sourceFrames = stem.size() / 2;
    const auto ratio = hba::showcase::kSr / o.sampleRate;
    const auto frames = static_cast<std::size_t>(std::floor(static_cast<double>(sourceFrames) / ratio));
    std::vector<float> left(frames);
    right.assign(frames, 0.0f);
    for (std::size_t i = 0; i < frames; ++i) {
        const auto at = static_cast<double>(i) * ratio;
        const auto n = static_cast<std::size_t>(at);
        const auto next = std::min(n + 1, sourceFrames - 1);
        const auto f = static_cast<float>(at - static_cast<double>(n));
        left[i] = stem[2 * n] + f * (stem[2 * next] - stem[2 * n]);
        right[i] = stem[2 * n + 1] + f * (stem[2 * next + 1] - stem[2 * n + 1]);
    }
    return left;
}

struct Head final : juce::AudioPlayHead {
    juce::Optional<PositionInfo> getPosition() const override { return info; }
    void at(double ppq, double bpm) {
        info.setIsPlaying(true);
        info.setBpm(bpm);
        info.setTimeSignature(TimeSignature{4, 4});
        info.setPpqPosition(ppq);
        info.setPpqPositionOfLastBarStart(std::floor(ppq / 4.0) * 4.0);
        info.setBarCount(static_cast<std::int64_t>(std::floor(ppq / 4.0)));
    }
    PositionInfo info;
};

void setParam(LivecutAudioProcessor& processor, lc::ParamId id, float real) {
    if (auto* p = processor.getParameterState().getParameter(hba::host::toJuce(lc::spec(id).key)))
        p->setValueNotifyingHost(p->convertTo0to1(real));
}

} // namespace

int main(int argc, char** argv) {
    Options o;
    try {
        if (!parse(argc, argv, o))
            return usage();
    } catch (const std::exception&) {
        return usage();
    }
    std::ifstream file(o.preset, std::ios::binary);
    if (!file) {
        std::cerr << "lc-render: cannot read " << o.preset << "\n";
        return 1;
    }
    std::stringstream text;
    text << file.rdbuf();
    std::string error;
    const auto preset = lc::parsePresetJson(text.str(), &error);
    if (!preset) {
        std::cerr << "lc-render: " << o.preset << ": " << error << "\n";
        return 1;
    }

    const juce::ScopedJuceInitialiser_GUI initialiser;
    constexpr int kBlock = 512;
    auto processor = std::make_unique<LivecutAudioProcessor>();
    processor->presets.apply(*preset);
    setParam(*processor, lc::ParamId::play, static_cast<float>(lc::Play::always));
    setParam(*processor, lc::ParamId::held, 1.0f);
    processor->setPlayConfigDetails(2, 2, o.sampleRate, kBlock);
    processor->setNonRealtime(true);
    processor->prepareToPlay(o.sampleRate, kBlock);
    const auto latency = std::max(0, processor->getLatencySamples());

    const auto wanted = static_cast<std::size_t>(std::llround(4.0 * o.bars * 60.0 / o.bpm * o.sampleRate));
    // Two bars more than asked, so the latency's worth of input is there to cut.
    std::vector<float> inputRight;
    const auto inputLeft = breakAt(o, o.bars + 2, inputRight);
    const auto total = wanted + static_cast<std::size_t>(latency);
    if (inputLeft.size() < total) {
        std::cerr << "lc-render: the input is shorter than the render\n";
        return 1;
    }

    Head head;
    processor->setPlayHead(&head);
    juce::AudioBuffer<float> buffer(2, kBlock);
    juce::MidiBuffer midi;
    std::vector<float> outLeft, outRight;
    outLeft.reserve(total);
    outRight.reserve(total);
    const auto beatsPerFrame = o.bpm / 60.0 / o.sampleRate;
    for (std::size_t at = 0; at < total; at += kBlock) {
        const auto count = static_cast<int>(std::min<std::size_t>(kBlock, total - at));
        buffer.setSize(2, count, false, false, true);
        for (int i = 0; i < count; ++i) {
            buffer.setSample(0, i, inputLeft[at + static_cast<std::size_t>(i)]);
            buffer.setSample(1, i, inputRight[at + static_cast<std::size_t>(i)]);
        }
        head.at(static_cast<double>(at) * beatsPerFrame, o.bpm);
        midi.clear();
        processor->processBlock(buffer, midi);
        for (int i = 0; i < count; ++i) {
            outLeft.push_back(buffer.getSample(0, i));
            outRight.push_back(buffer.getSample(1, i));
        }
    }
    processor->releaseResources();

    std::vector<float> interleaved;
    interleaved.reserve(wanted * 2);
    for (std::size_t i = 0; i < wanted; ++i) {
        interleaved.push_back(outLeft[i + static_cast<std::size_t>(latency)]);
        interleaved.push_back(outRight[i + static_cast<std::size_t>(latency)]);
    }
    if (!hba::core::writeWavFloat(o.out, interleaved, 2, static_cast<int>(std::lround(o.sampleRate)))) {
        std::cerr << "lc-render: cannot write " << o.out << "\n";
        return 1;
    }
    return 0;
}
