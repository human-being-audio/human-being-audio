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
    bool expectQualityDifference = true;  // a dry monitor checks its processing budget separately
    bool qualityFollowsBlockMode = false; // for processors that can change quality at one latency
    // Sets the sound under test before the processor is prepared (its parameters, a preset).
    std::function<void(juce::AudioProcessor&)> patch;
};

struct BounceTake {
    std::vector<float> left, right;
    int latency = 0;
    bool finite = true;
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
template <class ProcessorT>
BounceTake bounce(ProcessorT& processor, const BounceSetup& setup, bool switchAfterPrepare = false) {
    if (setup.patch)
        setup.patch(processor);
    setParameter(processor, setup.qualityId, static_cast<float>(setup.liveStep));
    processor.renderQuality.set(setup.renderStep);
    processor.setNonRealtime(setup.offline);
    processor.prepareToPlay(setup.sampleRate, setup.blockSize);

    BounceTake take;
    take.latency = std::max(0, processor.getLatencySamples());
    // Some hosts first announce an export in the process callback. This must never leave
    // the latency reported at activation out of step with the samples the host gets.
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
        if (switchAfterPrepare) {
            const bool flip = setup.qualityFollowsBlockMode || (start >= total / 3 && start < total * 2 / 3);
            const bool offline = flip != setup.offline;
            if (processor.isNonRealtime() != offline)
                processor.setNonRealtime(offline);
        }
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
        if (take.latency != processor.getLatencySamples())
            throw std::runtime_error("Latency changed during a render");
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
    for (const auto* channel : {&take.left, &take.right})
        if (!std::all_of(channel->begin(), channel->end(), [](float s) { return std::isfinite(s); }))
            take.finite = false;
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
    // The same instance returns to live playback. A mode change without preparing again
    // must also preserve the latency and match the reference for the step the host expects.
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

// Fresh instances are exact references. A reused instance can keep voice phases across preparations,
// so compare its level and folded energy to those references after settling, on both channels.
template <class Make>
RenderQualityFindings compareRenderQuality(Make make, BounceSetup setup, int onRender, double f0, int settle = 8192) {
    std::puts("[hba-probe] compareRenderQuality");
    RenderQualityFindings found;
    const auto run = [&](auto& processor, int live, int chosen, bool offline, bool flip = false) {
        auto s = setup;
        s.liveStep = live;
        s.renderStep = chosen;
        s.offline = offline;
        auto take = bounce(processor, s, flip);
        found.finite = found.finite && take.finite;
        for (const auto* channel : {&take.left, &take.right})
            if (std::none_of(channel->begin(), channel->end(), [](float x) { return x != 0.f; }))
                throw std::runtime_error("Silent channel in a render quality comparison");
        return take;
    };
    const auto play = [&](int live, int chosen, bool offline, bool flip = false) {
        auto processor = make();
        return run(*processor, live, chosen, offline, flip);
    };
    const auto same = [](const BounceTake& a, const BounceTake& b) {
        return a.latency == b.latency && a.left == b.left && a.right == b.right;
    };
    const auto fold = [&](const std::vector<float>& side) {
        const auto skip = std::min(static_cast<std::size_t>(std::max(0, settle)), side.size());
        return hba::dsp::probe::inharmonicDb(side.data() + skip, side.size() - skip, f0, setup.sampleRate);
    };
    const auto energy = [](const std::vector<float>& side) {
        double sum = 0.;
        for (const auto x : side)
            sum += static_cast<double>(x) * x;
        return sum;
    };
    const auto close = [&](const std::vector<float>& a, const std::vector<float>& b) {
        return std::abs(fold(a) - fold(b)) <= 1.0 && std::abs(10.0 * std::log10(energy(a) / energy(b))) <= 1.0;
    };
    constexpr int asLive = hba::core::kRenderAsLive;
    const auto live = play(setup.liveStep, asLive, false);
    const auto bounced = play(setup.liveStep, onRender, true);
    const auto stepLive = play(onRender, asLive, false);
    found.liveUntouched = same(live, play(setup.liveStep, onRender, false));
    found.asLiveBouncesLive = same(live, play(setup.liveStep, asLive, true));
    found.bounceIsThatStep = same(bounced, stepLive);
    // The player may have raised the live step after picking an export step. The saved
    // choice then acts as a floor, never a downgrade.
    for (int step = setup.liveStep + 1; step < onRender; ++step) {
        const auto intermediate = play(step, asLive, false);
        const auto upgrade = play(setup.liveStep, step, true);
        const auto higher = play(onRender, step, true);
        found.bounceIsThatStep = found.bounceIsThatStep && same(intermediate, upgrade) && same(higher, stepLive);
    }
    found.liveLatency = live.latency;
    found.bounceLatency = bounced.latency;
    found.liveFoldDb = fold(live.left);
    found.bounceFoldDb = fold(bounced.left);
    found.switchesBack = true;
    {
        auto processor = make();
        for (const bool offline : {false, true, false}) {
            const auto take = run(*processor, setup.liveStep, onRender, offline);
            const auto& fresh = offline ? bounced : live;
            if (take.latency != fresh.latency || !close(take.left, fresh.left) || !close(take.right, fresh.right))
                found.switchesBack = false;
        }
    }
    for (const bool offline : {false, true}) {
        const auto flipped = play(setup.liveStep, onRender, offline, true);
        const auto& reference = offline != setup.qualityFollowsBlockMode ? bounced : live;
        if (!same(flipped, reference))
            found.switchesBack = false;
    }
    double apart = 0.0;
    for (std::size_t i = 0; i < live.left.size(); ++i) {
        const double dl = static_cast<double>(bounced.left[i]) - live.left[i];
        const double dr = static_cast<double>(bounced.right[i]) - live.right[i];
        apart += dl * dl + dr * dr;
    }
    const double heard = energy(live.left) + energy(live.right);
    found.differenceDb = 10.0 * std::log10(std::max(apart, 1.0e-30) / std::max(heard, 1.0e-30));
    if (setup.expectQualityDifference && apart == 0.)
        throw std::runtime_error("Quality did not change any sample in the render quality comparison");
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
