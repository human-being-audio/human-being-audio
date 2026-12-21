// SPDX-License-Identifier: GPL-3.0-or-later
// For tests: a product played live and bounced offline, so a test can hold the on-render Quality
// (hba/host/render_quality.h) to what it promises. A take is what the host gets after the processor's latency: an
// instrument holds one note from the first sample, an effect plays a sine on each channel of its main input.
#pragma once

#include <hba/dsp/probe.h>
#include <hba/host/render_quality.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <stdexcept>
#include <vector>

namespace hba::host {

struct BounceSetup {
    juce::String qualityId = "quality"; // the live Quality parameter
    int liveStep = 0;
    int renderStep = hba::core::kRenderAsLive;
    bool offline = false;
    double sampleRate = 48000.0;
    int blockSize = 512;
    int frames = 1 << 15; // kept after the latency
    int note = 100;       // an instrument's note (E7, 2637 Hz: 48 kHz is no small multiple of it)
    float velocity = 1.0f;
    double inputHz = 2637.02; // an effect's input
    float inputLevel = 0.9f;
    // Sets the sound under test before the processor is prepared (its parameters, a preset).
    std::function<void(juce::AudioProcessor&)> patch;
};

struct BounceTake {
    std::vector<float> left, right;
    int latency = 0;
};

// Throws for an id the processor does not have, so a test's patch cannot silently miss.
inline void setParameter(juce::AudioProcessor& processor, const juce::String& id, float real) {
    for (auto* parameter : processor.getParameters()) {
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter); ranged && ranged->paramID == id) {
            ranged->setValueNotifyingHost(ranged->convertTo0to1(real));
            return;
        }
    }
    throw std::invalid_argument(("no parameter " + id).toStdString());
}

// Plays `processor` as the setup says, in the order a host does: the sound, the live Quality, the on-render step,
// the process mode, then prepareToPlay. ProcessorT keeps an hba::host::RenderQuality as `renderQuality`.
template <class ProcessorT> BounceTake bounce(ProcessorT& processor, const BounceSetup& setup) {
    if (setup.patch)
        setup.patch(processor);
    setParameter(processor, setup.qualityId, static_cast<float>(setup.liveStep));
    processor.renderQuality.set(setup.renderStep);
    processor.setNonRealtime(setup.offline);
    processor.prepareToPlay(setup.sampleRate, setup.blockSize);

    BounceTake take;
    take.latency = std::max(0, processor.getLatencySamples());
    const int total = take.latency + setup.frames;
    const int channels =
        std::max(2, std::max(processor.getTotalNumInputChannels(), processor.getTotalNumOutputChannels()));
    const int inputs = processor.getMainBusNumInputChannels();
    juce::AudioBuffer<float> buffer(channels, setup.blockSize);
    juce::MidiBuffer midi;
    take.left.reserve(static_cast<std::size_t>(total));
    take.right.reserve(static_cast<std::size_t>(total));
    constexpr double twoPi = 6.283185307179586;
    for (int start = 0; start < total; start += setup.blockSize) {
        const int n = std::min(setup.blockSize, total - start);
        juce::AudioBuffer<float> block(buffer.getArrayOfWritePointers(), channels, n);
        block.clear();
        midi.clear();
        if (inputs > 0) {
            for (int i = 0; i < n; ++i) {
                const auto s =
                    static_cast<float>(setup.inputLevel * std::sin(twoPi * setup.inputHz *
                                                                   static_cast<double>(start + i) / setup.sampleRate));
                for (int ch = 0; ch < inputs; ++ch)
                    block.setSample(ch, i, s);
            }
        } else if (start == 0) {
            midi.addEvent(juce::MidiMessage::noteOn(1, setup.note, setup.velocity), 0);
        }
        processor.processBlock(block, midi);
        for (int i = 0; i < n; ++i) {
            take.left.push_back(block.getSample(0, i));
            take.right.push_back(block.getSample(processor.getTotalNumOutputChannels() > 1 ? 1 : 0, i));
        }
    }
    if (inputs == 0) { // the transport stops: the note is let go, as a host does, before the next take
        juce::AudioBuffer<float> block(buffer.getArrayOfWritePointers(), channels, setup.blockSize);
        block.clear();
        midi.clear();
        midi.addEvent(juce::MidiMessage::noteOff(1, setup.note), 0);
        processor.processBlock(block, midi);
    }
    processor.releaseResources();
    take.left.erase(take.left.begin(), take.left.begin() + take.latency);
    take.right.erase(take.right.begin(), take.right.begin() + take.latency);
    return take;
}

struct RenderQualityFindings {
    // Played live, choosing an on-render step changes nothing, sample for sample.
    bool liveUntouched = false;
    // Rendered offline with As live, the bounce is what plays live.
    bool asLiveBouncesLive = false;
    // Rendered offline with the on-render step, the bounce is that step played live, latency included.
    bool bounceIsThatStep = false;
    // One processor played live, rendered, then played live again reports and plays each step in turn: the live
    // latency, the bounce's, the live one again, each take folding within 1 dB of the fresh processor's.
    bool switchesBack = false;
    int liveLatency = 0;
    int bounceLatency = 0;
    // Energy off the note's harmonics (folded partials) relative to on them, once the attack has passed.
    double liveFoldDb = 0.0;
    double bounceFoldDb = 0.0;
    // How far the bounce is from the live take: the power of their difference against the live take's, in dB.
    double differenceDb = -300.0;
    bool finite = true;
};

// Plays `setup` five ways, each on a fresh processor from `make` (a std::unique_ptr to a processor with a
// `renderQuality`): live at setup.liveStep, live with `onRender` chosen, offline As live, offline with `onRender`,
// and live at `onRender`; then three times on one processor, live, offline and live, with `onRender` chosen. `f0` is
// what the take's harmonics are measured against; the first `settle` samples are left out of the fold.
template <class Make>
RenderQualityFindings compareRenderQuality(Make make, BounceSetup setup, int onRender, double f0, int settle = 8192) {
    std::puts("[hba-probe] compareRenderQuality");
    const auto play = [&](int live, int chosen, bool offline) {
        auto processor = make();
        auto s = setup;
        s.liveStep = live;
        s.renderStep = chosen;
        s.offline = offline;
        return bounce(*processor, s);
    };
    const auto live = play(setup.liveStep, hba::core::kRenderAsLive, false);
    const auto liveChosen = play(setup.liveStep, onRender, false);
    const auto asLive = play(setup.liveStep, hba::core::kRenderAsLive, true);
    const auto bounced = play(setup.liveStep, onRender, true);
    const auto stepLive = play(onRender, hba::core::kRenderAsLive, false);

    const auto same = [](const BounceTake& a, const BounceTake& b) {
        return a.latency == b.latency && a.left == b.left && a.right == b.right;
    };
    const auto fold = [&](const BounceTake& take) {
        const auto skip = std::min(static_cast<std::size_t>(std::max(0, settle)), take.left.size());
        return hba::dsp::probe::inharmonicDb(take.left.data() + skip, take.left.size() - skip, f0, setup.sampleRate);
    };
    RenderQualityFindings found;
    found.liveUntouched = same(live, liveChosen);
    found.asLiveBouncesLive = same(live, asLive);
    found.bounceIsThatStep = same(bounced, stepLive);
    found.liveLatency = live.latency;
    found.bounceLatency = bounced.latency;
    found.liveFoldDb = fold(live);
    found.bounceFoldDb = fold(bounced);
    {
        auto processor = make();
        auto s = setup;
        s.renderStep = onRender;
        const auto within1dB = [](double a, double b) { return std::abs(a - b) <= 1.0; };
        bool holds = true;
        for (const bool offline : {false, true, false}) {
            s.offline = offline;
            const auto take = bounce(*processor, s);
            const auto& fresh = offline ? bounced : live;
            holds = holds && take.latency == fresh.latency && within1dB(fold(take), fold(fresh));
        }
        found.switchesBack = holds;
    }
    double heard = 0.0, apart = 0.0;
    for (std::size_t i = 0; i < std::min(live.left.size(), bounced.left.size()); ++i) {
        heard += static_cast<double>(live.left[i]) * live.left[i];
        const double d = static_cast<double>(bounced.left[i]) - live.left[i];
        apart += d * d;
    }
    found.differenceDb = 10.0 * std::log10(std::max(apart, 1.0e-30) / std::max(heard, 1.0e-30));
    for (const auto* take : {&live, &bounced})
        for (const auto& side : {take->left, take->right})
            for (const float s : side)
                found.finite = found.finite && std::isfinite(s);
    return found;
}

struct RenderQualitySession {
    int restored = hba::core::kRenderAsLive; // the step a saved session brings back
    int oldSession = 0;                      // a session saved without one, loaded over a chosen step
};

// Saves a session with `step` chosen and loads it into a fresh processor; then loads a session that never chose
// one (as every session saved before the choice existed) over a processor that has.
template <class Make> RenderQualitySession checkRenderQualitySession(Make make, int step) {
    std::puts("[hba-probe] checkRenderQualitySession");
    RenderQualitySession found;
    juce::MemoryBlock chosen;
    {
        auto processor = make();
        processor->renderQuality.set(step);
        processor->getStateInformation(chosen);
    }
    {
        auto processor = make();
        processor->setStateInformation(chosen.getData(), static_cast<int>(chosen.getSize()));
        found.restored = processor->renderQuality.step();
    }
    juce::MemoryBlock plain;
    make()->getStateInformation(plain);
    auto processor = make();
    processor->renderQuality.set(step);
    processor->setStateInformation(plain.getData(), static_cast<int>(plain.getSize()));
    found.oldSession = processor->renderQuality.step();
    return found;
}

} // namespace hba::host
