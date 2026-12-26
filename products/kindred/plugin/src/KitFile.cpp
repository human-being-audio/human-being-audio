// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "KitFile.h"
#include <hba/core/smf.h>
#include <hba/core/wav.h>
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

std::vector<std::uint8_t> beatMidi(const Beat& beat, const Params& params, std::span<const BeatStep> steps,
                                   double bpm) {
    constexpr std::uint32_t ppq = 960;
    const auto tick = [](double beats) { return static_cast<std::uint32_t>(std::lround(beats * ppq)); };
    const auto end = static_cast<std::uint32_t>(chainBars(beat.chain)) * 4 * ppq;
    std::vector<hba::core::SmfEvent> events;
    for (std::size_t s = 0; s < steps.size(); ++s) {
        const auto& [variation, step, beats] = steps[s];
        const auto on = tick(beats), off = s + 1 < steps.size() ? tick(steps[s + 1].beats) : end;
        for (std::size_t pad = 0; pad < kPads; ++pad)
            if (const auto velocity = beat.patterns[variation].steps[pad][step]; velocity && audible(params, pad)) {
                const auto note = static_cast<std::uint8_t>(kPadNotes[pad]);
                // An off sorts before an on at the same tick, so a repeated note sounds again.
                events.push_back(hba::core::SmfEvent::msg(on, 1, 0x99, note, velocity));
                events.push_back(hba::core::SmfEvent::msg(off, 0, 0x89, note, 0));
            }
    }
    return hba::core::encodeSmfType0(std::move(events), ppq, bpm, end);
}
std::size_t beatNotes(const Beat& beat, const Params& params) {
    std::size_t count = 0;
    for (std::size_t b = 0; b < chainBars(beat.chain); ++b)
        for (std::size_t pad = 0; pad < kPads; ++pad)
            if (audible(params, pad))
                count += static_cast<std::size_t>(std::ranges::count_if(
                    beat.patterns[variationAt(beat.chain, b)].steps[pad], [](auto v) { return v > 0; }));
    return count;
}

bool writeWav(const juce::File& file, std::span<const float> interleaved, double rate) {
    if (interleaved.empty())
        return false;
    const auto part = file.getSiblingFile("." + file.getFileName() + ".part");
    if (hba::core::writeWavFloat(part.getFullPathName().toStdString(), interleaved, 2, juce::roundToInt(rate)) &&
        part.moveFileTo(file))
        return true;
    (void)part.deleteFile();
    return false;
}
} // namespace kd::kit
