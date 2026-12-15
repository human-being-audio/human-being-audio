// SPDX-License-Identifier: GPL-3.0-or-later
// For tests: an effect played, then bypassed by its host while quieter audio still passes, and what its editor shows
// of each: while bypassed, both meters at the level of what passes, no gain reduction, and the engine at rest. The
// test every effect runs; a product adds its own checks of the report it publishes at rest.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <cmath>
#include <concepts>
#include <optional>
#include <sstream>
#include <string>

namespace hba::host {

// What an editor shows of an effect's audio in one frame.
struct MeterFrame {
    std::optional<float> inLeftDb, inRightDb; // where the effect meters its input
    float outLeftDb = -100.0f, outRightDb = -100.0f;
    float gainReductionDb = 0.0f;
    bool sounding = false;               // the engine reports something playing through it
    std::optional<float> spectrumPeakDb; // the loudest band of the spectrum it draws, where it draws one
};

struct BypassSetup {
    double sampleRate = 48000.0;
    int blockSize = 512;
    double hz = 220.0;
    float playedLevel = 0.9f;  // the sine the effect plays
    float passingLevel = 0.5f; // the sine that passes while it is bypassed
    int blocks = 20;           // of each
};

struct BypassedTake {
    MeterFrame played;   // after the blocks the effect played
    MeterFrame bypassed; // after the blocks its host bypassed
    float passingDb = 0.0f;

    // What the bypassed frame shows wrongly, a line each; empty when it shows the audio passing and nothing else.
    std::string faults(float marginDb = 0.05f) const {
        std::ostringstream out;
        const auto meter = [&](const char* name, float shownDb) {
            if (!(std::abs(shownDb - passingDb) <= marginDb))
                out << "the " << name << " meter reads " << shownDb << " dB while " << passingDb << " dB passes\n";
        };
        if (bypassed.inLeftDb)
            meter("left input", *bypassed.inLeftDb);
        if (bypassed.inRightDb)
            meter("right input", *bypassed.inRightDb);
        meter("left output", bypassed.outLeftDb);
        meter("right output", bypassed.outRightDb);
        if (bypassed.gainReductionDb != 0.0f)
            out << "the gain reduction reads " << bypassed.gainReductionDb << " dB with nothing reduced\n";
        if (bypassed.sounding)
            out << "the engine reports something playing through it\n";
        if (bypassed.spectrumPeakDb && !(*bypassed.spectrumPeakDb > passingDb - 10.0f))
            out << "the spectrum's loudest band reads " << *bypassed.spectrumPeakDb << " dB while " << passingDb
                << " dB passes\n";
        return out.str();
    }
};

// Prepares `proc`, plays the setup's louder sine through processBlock, then the quieter one through
// processBlockBypassed until the effect's latency of the louder one has left it, and takes a frame of each from
// `frame(secondsSinceTheFrameBefore)`. Set the sound under test before the call.
template <std::invocable<float> Frame>
BypassedTake meterBypassed(juce::AudioProcessor& proc, Frame&& frame, const BypassSetup& setup = {}) {
    proc.prepareToPlay(setup.sampleRate, setup.blockSize);
    const int mainChannels = std::max(1, proc.getMainBusNumInputChannels());
    const int channels = std::max({2, proc.getTotalNumInputChannels(), proc.getTotalNumOutputChannels()});
    juce::AudioBuffer<float> buffer(channels, setup.blockSize);
    juce::MidiBuffer midi;
    constexpr double twoPi = 6.283185307179586;
    long long at = 0;
    const auto fill = [&](float level) {
        buffer.clear();
        for (int i = 0; i < setup.blockSize; ++i, ++at) {
            const auto sample =
                static_cast<float>(level * std::sin(twoPi * setup.hz * static_cast<double>(at) / setup.sampleRate));
            for (int ch = 0; ch < mainChannels; ++ch)
                buffer.setSample(ch, i, sample);
        }
        midi.clear();
    };

    BypassedTake take;
    take.passingDb = 20.0f * std::log10(setup.passingLevel);
    for (int b = 0; b < setup.blocks; ++b) {
        fill(setup.playedLevel);
        proc.processBlock(buffer, midi);
    }
    take.played = frame(0.016f);

    // A bypassed effect first plays its latency's length of what came in before the bypass.
    const int leaving = std::max(0, proc.getLatencySamples()) / setup.blockSize + 2;
    for (int b = 0; b < leaving; ++b) {
        fill(setup.passingLevel);
        proc.processBlockBypassed(buffer, midi);
    }
    (void)frame(0.016f);
    for (int b = 0; b < setup.blocks; ++b) {
        fill(setup.passingLevel);
        proc.processBlockBypassed(buffer, midi);
    }
    // A second, so a meter that falls has fallen from the louder sine to the one passing.
    take.bypassed = frame(1.0f);
    proc.releaseResources();
    return take;
}

// For an effect whose meters hold every block's peak until its editor reads them: bypassed, one block of the setup's
// quieter sine and then silence until it has left, all before one frame, which must still show that block.
template <std::invocable<float> Frame>
MeterFrame meterBypassedBurst(juce::AudioProcessor& proc, Frame&& frame, const BypassSetup& setup = {}) {
    proc.prepareToPlay(setup.sampleRate, setup.blockSize);
    const int mainChannels = std::max(1, proc.getMainBusNumInputChannels());
    const int channels = std::max({2, proc.getTotalNumInputChannels(), proc.getTotalNumOutputChannels()});
    juce::AudioBuffer<float> buffer(channels, setup.blockSize);
    juce::MidiBuffer midi;
    constexpr double twoPi = 6.283185307179586;
    const int leaving = std::max(0, proc.getLatencySamples()) / setup.blockSize + 2;
    const auto bypass = [&](float level) {
        buffer.clear();
        for (int i = 0; i < setup.blockSize; ++i)
            for (int ch = 0; ch < mainChannels; ++ch)
                buffer.setSample(ch, i, static_cast<float>(level * std::sin(twoPi * setup.hz * i / setup.sampleRate)));
        midi.clear();
        proc.processBlockBypassed(buffer, midi);
    };
    for (int b = 0; b < leaving; ++b)
        bypass(0.0f);
    (void)frame(0.016f);
    bypass(setup.passingLevel);
    for (int b = 0; b < leaving; ++b)
        bypass(0.0f);
    const MeterFrame shown = frame(0.016f);
    proc.releaseResources();
    return shown;
}

// The take of an effect whose editor reads a StereoAnalysisChannel, with the editor's whole frame of each, for the
// product's own checks of the report it publishes at rest.
template <class Visuals> struct AnalysedBypassedTake : BypassedTake {
    Visuals playedFrame{};
    Visuals bypassedFrame{};
};

// For an effect that keeps its StereoAnalysisChannel as `proc.analysis`: meterBypassed<ns::ui::Visuals>(proc).
template <class Visuals, class Processor>
    requires requires(Processor& proc, Visuals& visuals) { proc.analysis.update(visuals, 0.0f); }
AnalysedBypassedTake<Visuals> meterBypassed(Processor& proc, const BypassSetup& setup = {}) {
    AnalysedBypassedTake<Visuals> take;
    Visuals visuals{};
    int frames = 0;
    const auto frame = [&](float seconds) {
        proc.analysis.update(visuals, seconds);
        (frames++ == 0 ? take.playedFrame : take.bypassedFrame) = visuals;
        MeterFrame shown;
        if constexpr (requires { visuals.inPeakDbLeft; }) {
            shown.inLeftDb = visuals.inPeakDbLeft;
            shown.inRightDb = visuals.inPeakDbRight;
        }
        shown.outLeftDb = visuals.peakDbLeft;
        shown.outRightDb = visuals.peakDbRight;
        shown.gainReductionDb = visuals.gainReductionDb;
        shown.sounding = visuals.engine.active;
        if constexpr (requires { visuals.inputSpectrumDb; })
            shown.spectrumPeakDb = *std::ranges::max_element(visuals.inputSpectrumDb);
        else if constexpr (requires { visuals.spectrumDb; })
            shown.spectrumPeakDb = *std::ranges::max_element(visuals.spectrumDb);
        return shown;
    };
    static_cast<BypassedTake&>(take) = meterBypassed(static_cast<juce::AudioProcessor&>(proc), frame, setup);
    return take;
}

} // namespace hba::host
