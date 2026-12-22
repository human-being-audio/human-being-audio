// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "KitFile.h"
#include <hba/core/smf.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <cmath>
#include <utility>

namespace kd::kit {

juce::String padRole(std::size_t pad, const Labels& labels, bool filled) {
    if (pad < kFlex || (pad < kPads && filled))
        return kRoles[pad < kFlex ? pad : labels[pad]].data();
    return "Flex " + juce::String(static_cast<int>(pad - kFlex + 1));
}
juce::String padFileName(std::size_t pad, const Labels& labels, const juce::String& sound) {
    const auto number = juce::String(static_cast<int>(pad + 1)).paddedLeft('0', 2);
    return juce::File::createLegalFileName(number + " " + padRole(pad, labels, true) + " - " + sound);
}

std::vector<std::uint8_t> beatMidi(const Beat& beat, const Params& params, const ModRoutes& routes, double bpm) {
    const float swing = Matrix::apply(params, Matrix::sums(routes, restingSources(params)))[ParamId::swing];
    constexpr std::uint32_t ppq = 960, bar = 4 * ppq;
    std::array<std::uint32_t, kSteps + 1> at{};
    double beats = 0;
    for (std::size_t t = 0; t < kSteps; ++t) {
        at[t] = static_cast<std::uint32_t>(std::lround(beats * ppq));
        beats += stepBeats(t, swing);
    }
    at[kSteps] = bar;
    const auto bars = chainBars(beat.chain);
    std::vector<hba::core::SmfEvent> events;
    for (std::size_t b = 0; b < bars; ++b) {
        const auto& steps = beat.patterns[variationAt(beat.chain, b)].steps;
        const auto base = static_cast<std::uint32_t>(b) * bar;
        for (std::size_t t = 0; t < kSteps; ++t)
            for (std::size_t pad = 0; pad < kPads; ++pad)
                if (const auto velocity = steps[pad][t]) {
                    const auto note = static_cast<std::uint8_t>(kPadNotes[pad]);
                    // An off sorts before an on at the same tick, so a repeated note sounds again.
                    events.push_back(hba::core::SmfEvent::msg(base + at[t], 1, 0x99, note, velocity));
                    events.push_back(hba::core::SmfEvent::msg(base + at[t + 1], 0, 0x89, note, 0));
                }
    }
    return hba::core::encodeSmfType0(std::move(events), ppq, bpm, static_cast<std::uint32_t>(bars) * bar);
}
std::size_t beatNotes(const Beat& beat) {
    std::size_t count = 0;
    for (std::size_t b = 0; b < chainBars(beat.chain); ++b)
        for (const auto& row : beat.patterns[variationAt(beat.chain, b)].steps)
            count += static_cast<std::size_t>(std::ranges::count_if(row, [](auto v) { return v > 0; }));
    return count;
}

bool writeWav24(const juce::File& file, std::span<const float> interleaved, double rate) {
    const auto frames = interleaved.size() / 2;
    if (!frames || frames > static_cast<std::size_t>(std::numeric_limits<int>::max()) || !(rate > 0))
        return false;
    const auto part = file.getSiblingFile("." + file.getFileName() + ".part");
    {
        (void)part.deleteFile();
        auto file_ = std::make_unique<juce::FileOutputStream>(part);
        if (!file_->openedOk())
            return false;
        std::unique_ptr<juce::OutputStream> stream = std::move(file_);
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor(
            stream, juce::AudioFormatWriterOptions{}.withSampleRate(rate).withNumChannels(2).withBitsPerSample(24));
        if (!writer)
            return false;
        juce::AudioBuffer<float> buffer(2, static_cast<int>(frames));
        for (std::size_t n = 0; n < frames; ++n) {
            buffer.setSample(0, static_cast<int>(n), interleaved[2 * n]);
            buffer.setSample(1, static_cast<int>(n), interleaved[2 * n + 1]);
        }
        if (!writer->writeFromAudioSampleBuffer(buffer, 0, static_cast<int>(frames)) || !writer->flush()) {
            writer.reset();
            (void)part.deleteFile();
            return false;
        }
    }
    if (part.moveFileTo(file))
        return true;
    (void)part.deleteFile();
    return false;
}
} // namespace kd::kit
