// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// A stand-in DAW: three tracks with Stage (drums, layer 1, layer 2) and Stage Sound on the main track, run at real-time
// pace with a rolling transport. Prints READY once they are prepared and a DONE line at the end. With the Stage Screen
// open they connect to it like any plug-in; without it they play on.
//   stage-host [seconds] [bpm] [blockSize]
#include "PluginProcessor.h"
#include "SoundProcessor.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <span>
#include <thread>
#include <vector>

namespace {

struct Transport final : juce::AudioPlayHead {
    double ppq{0.0};
    double bpm{174.0};
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info;
        info.setIsPlaying(true);
        info.setBpm(bpm);
        info.setPpqPosition(ppq);
        info.setTimeSignature(TimeSignature{4, 4});
        return info;
    }
};

struct Hit {
    double beat;
    int note;
    float velocity;
};
constexpr Hit pattern[] = {{0.0, 36, 1.0F}, {1.0, 38, 0.9F}, {2.5, 36, 1.0F}, {3.0, 38, 0.9F},
                           {0.0, 42, 0.6F}, {0.5, 42, 0.6F}, {1.0, 42, 0.6F}, {1.5, 42, 0.6F},
                           {2.0, 42, 0.6F}, {2.5, 42, 0.6F}, {3.0, 42, 0.6F}, {3.5, 42, 0.6F}};

// Scene clips in absolute beats. Each first note starts before the Screen can connect, or overlaps the next, so the
// Screen must learn of held notes and cut between scenes.
struct Span {
    double on;
    double off;
    int note;
};
constexpr Span back[] = {{0.0, 14.0, 60}, {12.0, 24.0, 62}};
constexpr Span front[] = {{6.0, 10.0, 60}, {16.0, 22.0, 62}, {20.0, 30.0, 60}};

struct Track {
    st::PluginProcessor processor;
    bool drums{false};
    std::span<const Span> clip;
    juce::MidiBuffer midi;
};

} // namespace

int main(int argc, char** argv) {
    const double seconds = argc > 1 ? std::atof(argv[1]) : 20.0;
    const double bpm = argc > 2 ? std::atof(argv[2]) : 174.0;
    const int blockSize = argc > 3 ? std::max(16, std::atoi(argv[3])) : 256;
    constexpr double sampleRate = 48000.0;

    const juce::ScopedJuceInitialiser_GUI juce;
    Transport transport;
    transport.bpm = bpm;
    std::vector<std::unique_ptr<Track>> tracks;
    for (int role = 0; role < 3; ++role) {
        auto& track = *tracks.emplace_back(std::make_unique<Track>());
        track.drums = role == 0;
        track.clip = role == 1 ? std::span<const Span>(back) : role == 2 ? std::span<const Span>(front) : track.clip;
        track.processor.setRole(role);
        track.processor.enableAllBuses(); // the sidechain, which every track here is given the song on
        track.processor.setPlayHead(&transport);
        track.processor.setRateAndBufferSizeDetails(sampleRate, blockSize);
        track.processor.prepareToPlay(sampleRate, blockSize);
    }
    // Layer 2's first knob, set apart so the Screen can tell whose knobs it shows.
    auto* knob = tracks[2]->processor.state.getParameter("knob1");
    knob->setValueNotifyingHost(0.9F);
    st::SoundProcessor song;
    song.setPlayHead(&transport);
    song.setRateAndBufferSizeDetails(sampleRate, blockSize);
    song.prepareToPlay(sampleRate, blockSize);

    std::printf("READY\n");
    std::fflush(stdout);

    juce::AudioBuffer<float> mix(2, blockSize), buffer(2, blockSize);
    juce::MidiBuffer noMidi;
    std::int64_t sinceKick = 1 << 30, sinceSnare = 1 << 30;
    unsigned noise = 1;
    const double beatsPerSample = bpm / (60.0 * sampleRate);
    const auto blocks = static_cast<std::int64_t>(seconds * sampleRate / blockSize);
    const auto start = std::chrono::steady_clock::now();
    for (std::int64_t block = 0; block < blocks; ++block) {
        const double from = static_cast<double>(block * blockSize) * beatsPerSample;
        const double to = from + blockSize * beatsPerSample;
        const auto offset = [&](double at) {
            return juce::jlimit(0, blockSize - 1, static_cast<int>((at - from) / beatsPerSample));
        };
        transport.ppq = from;
        int kickAt = -1, snareAt = -1;
        for (auto& track : tracks) {
            track->midi.clear();
            for (const auto& hit : pattern) {
                // The next occurrence of this hit at or after `from`.
                const double at = hit.beat + std::ceil((from - hit.beat) / 4.0) * 4.0;
                if (!track->drums || at >= to)
                    continue;
                kickAt = hit.note == 36 ? offset(at) : kickAt;
                snareAt = hit.note == 38 ? offset(at) : snareAt;
                track->midi.addEvent(juce::MidiMessage::noteOn(1, hit.note, hit.velocity), offset(at));
                track->midi.addEvent(juce::MidiMessage::noteOff(1, hit.note),
                                     juce::jmin(blockSize - 1, offset(at) + 1));
            }
            for (const auto& span : track->clip) {
                if (span.off >= from && span.off < to)
                    track->midi.addEvent(juce::MidiMessage::noteOff(1, span.note), offset(span.off));
                if (span.on >= from && span.on < to)
                    track->midi.addEvent(juce::MidiMessage::noteOn(1, span.note, 1.0F), offset(span.on));
            }
        }
        // The song, sample-exact with the notes: each kick a one-sample click and a 55 Hz thump, each snare a burst of
        // noise.
        for (int i = 0; i < blockSize; ++i) {
            sinceKick = i == kickAt ? 0 : sinceKick;
            sinceSnare = i == snareAt ? 0 : sinceSnare;
            const double k = static_cast<double>(sinceKick++) / sampleRate;
            const double s = static_cast<double>(sinceSnare++) / sampleRate;
            noise = noise * 1664525U + 1013904223U;
            const double hiss = static_cast<double>(noise) / 2147483648.0 - 1.0;
            const double thump = 0.6 * std::exp(-k * 18.0) * std::sin(2.0 * juce::MathConstants<double>::pi * 55.0 * k);
            const auto value = static_cast<float>((k == 0.0 ? 0.95 : thump) + 0.25 * std::exp(-s * 30.0) * hiss);
            mix.setSample(0, i, value);
            mix.setSample(1, i, value);
        }
        for (auto& track : tracks) {
            buffer.makeCopyOf(mix, true);
            track->processor.processBlock(buffer, track->midi);
        }
        song.processBlock(mix, noMidi);
        std::this_thread::sleep_until(
            start + std::chrono::duration<double>(static_cast<double>((block + 1) * blockSize) / sampleRate));
    }

    std::uint64_t dropped = 0;
    int connected = song.screenConnected() ? 1 : 0;
    for (const auto& track : tracks) {
        dropped += track->processor.dropped();
        connected += track->processor.screenConnected() ? 1 : 0;
    }
    std::printf("DONE dropped=%llu connected=%d\n", static_cast<unsigned long long>(dropped), connected);
    return 0;
}
