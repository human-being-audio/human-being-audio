// SPDX-License-Identifier: GPL-3.0-or-later
// Shared end-to-end microtuning verification for every studio polyphonic synth:
// measures rendered audio fundamental frequency (Hann-windowed DFT + golden-section peak
// refinement) under 12-TET, A4 reference pitch, Scala 19-TET .scl, 5-limit JI .scl + .kbm
// (including unmapped-key silence), live mid-note MTS-ESP master retuning, local-Scala-over-
// MTS-ESP precedence, real libMTSClient MTS SysEx retuning, and session XML state recall.
#pragma once

#include <hba/host/tuning.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace hba::host::test {

namespace tuning_detail {

inline constexpr double kPi = 3.14159265358979323846;

inline constexpr const char* k19TetScl = R"(! 19-tet.scl
19-tone equal temperament
 19
!
 63.157894736842105
 126.31578947368421
 189.47368421052633
 252.63157894736841
 315.78947368421052
 378.94736842105266
 442.10526315789474
 505.26315789421055
 568.42105263157896
 631.57894736842104
 694.73684210526324
 757.89473684210532
 821.05263157894740
 884.21052631578948
 947.36842105263156
 1010.5263157894737
 1073.6842105263158
 1136.8421052631579
 2/1
)";

inline constexpr const char* kSevenNoteJiScl = R"(! 7-note JI major
7-note 5-limit JI
 7
!
 9/8
 5/4
 4/3
 3/2
 5/3
 15/8
 2/1
)";

inline constexpr const char* kWhiteKeysKbm = R"(! white-keys.kbm
12
24
108
60
60
261.6255653
7
0
x
1
x
2
3
x
4
x
5
x
6
)";

// Magnitude of Hann-windowed DFT at exact continuous frequency `hz`.
inline double dftMagnitude(const std::vector<float>& x, std::size_t start, std::size_t count, double sampleRate,
                           double hz) {
    const double wStep = 2.0 * kPi * hz / sampleRate;
    const double invN = 1.0 / static_cast<double>(std::max<std::size_t>(count, 1u));
    double re = 0.0, im = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        const double win = 0.5 * (1.0 - std::cos(2.0 * kPi * static_cast<double>(i) * invN));
        const double s = static_cast<double>(x[start + i]) * win;
        const double ang = wStep * static_cast<double>(i);
        re += s * std::cos(ang);
        im -= s * std::sin(ang);
    }
    return std::hypot(re, im);
}

// Estimates the fundamental pitch in [minHz, maxHz] without using the expected answer: scans on a
// 2 Hz grid, takes the lowest strong spectral peak (within 10 dB of the strongest peak so bright
// harmonics never trick it into returning 2f0), then refines with golden-section search to <0.05 Hz.
inline double estimateFundamentalHz(const std::vector<float>& x, std::size_t start, std::size_t count,
                                    double sampleRate, double minHz = 180.0, double maxHz = 950.0) {
    constexpr double kStep = 2.0;
    const int nSteps = static_cast<int>(std::floor((maxHz - minHz) / kStep)) + 1;
    std::vector<double> mags(static_cast<std::size_t>(nSteps), 0.0);
    double maxMag = 0.0;
    for (int k = 0; k < nSteps; ++k) {
        const double f = minHz + static_cast<double>(k) * kStep;
        const double m = dftMagnitude(x, start, count, sampleRate, f);
        mags[static_cast<std::size_t>(k)] = m;
        maxMag = std::max(maxMag, m);
    }
    if (maxMag <= 1.0e-7)
        return 0.0;

    // Lowest local maximum at least 30% of the global spectral peak (robust fundamental picker).
    int bestK = -1;
    const double thresh = maxMag * 0.30;
    for (int k = 1; k + 1 < nSteps; ++k) {
        const auto ku = static_cast<std::size_t>(k);
        if (mags[ku] >= thresh && mags[ku] >= mags[ku - 1u] && mags[ku] >= mags[ku + 1u]) {
            bestK = k;
            break;
        }
    }
    if (bestK < 0)
        bestK = static_cast<int>(std::max_element(mags.begin(), mags.end()) - mags.begin());

    // Golden-section refinement around bestK * kStep.
    double a = std::max(minHz, minHz + static_cast<double>(bestK - 1) * kStep);
    double b = std::min(maxHz, minHz + static_cast<double>(bestK + 1) * kStep);
    constexpr double kInvPhi = 0.6180339887498949;
    double c = b - (b - a) * kInvPhi;
    double d = a + (b - a) * kInvPhi;
    double fc = dftMagnitude(x, start, count, sampleRate, c);
    double fd = dftMagnitude(x, start, count, sampleRate, d);
    for (int it = 0; it < 20; ++it) {
        if (fc > fd) {
            b = d;
            d = c;
            fd = fc;
            c = b - (b - a) * kInvPhi;
            fc = dftMagnitude(x, start, count, sampleRate, c);
        } else {
            a = c;
            c = d;
            fc = fd;
            d = a + (b - a) * kInvPhi;
            fd = dftMagnitude(x, start, count, sampleRate, d);
        }
    }
    return 0.5 * (a + b);
}

inline void setHostParam(juce::AudioProcessorValueTreeState& apvts, const char* id, float realValue) {
    auto* p = apvts.getParameter(id);
    REQUIRE(p != nullptr);
    p->setValueNotifyingHost(p->convertTo0to1(realValue));
}

template <class ProcessorT>
std::vector<float> renderSingleNote(ProcessorT& proc, int midiNote, double sampleRate = 48000.0,
                                    int totalSamples = 16384, const juce::MidiMessage* preludeMsg = nullptr) {
    constexpr int kBlock = 256;
    proc.reset();
    // Flush previous note tails until the engine is silent (handles synths with non-trivial release tails).
    juce::AudioBuffer<float> buf(std::max(2, proc.getTotalNumOutputChannels()), kBlock);
    juce::MidiBuffer midi;
    for (int f = 0; f < 400; ++f) {
        buf.clear();
        midi.clear();
        if (f == 0) {
            midi.addEvent(juce::MidiMessage::allNotesOff(1), 0);
            midi.addEvent(juce::MidiMessage::allSoundOff(1), 0);
        }
        proc.processBlock(buf, midi);
        if (f >= 4 && buf.getMagnitude(0, kBlock) < 1.0e-6f)
            break;
    }

    std::vector<float> mono;
    mono.reserve(static_cast<std::size_t>(totalSamples));
    for (int offset = 0; offset < totalSamples; offset += kBlock) {
        const int n = std::min(kBlock, totalSamples - offset);
        buf.setSize(std::max(2, proc.getTotalNumOutputChannels()), n, false, false, true);
        buf.clear();
        midi.clear();
        if (offset == 0) {
            if (preludeMsg != nullptr)
                midi.addEvent(*preludeMsg, 0);
            midi.addEvent(juce::MidiMessage::noteOn(1, midiNote, static_cast<std::uint8_t>(110)), 0);
        }
        proc.processBlock(buf, midi);
        const float* l = buf.getReadPointer(0);
        const float* r = buf.getNumChannels() > 1 ? buf.getReadPointer(1) : l;
        for (int i = 0; i < n; ++i)
            mono.push_back(0.5f * (l[i] + r[i]));
    }
    // Release the note cleanly.
    buf.setSize(std::max(2, proc.getTotalNumOutputChannels()), kBlock, false, false, true);
    buf.clear();
    midi.clear();
    midi.addEvent(juce::MidiMessage::noteOff(1, midiNote), 0);
    proc.processBlock(buf, midi);
    (void)sampleRate;
    return mono;
}

struct MockMtsMaster {
    std::atomic<bool> online{true};
    std::atomic<double> note69Hz{440.0};
    std::atomic<bool> filterNote61{false};

    MtsProvider provider() noexcept {
        return {
            this,
            [](void* u, MTSClient*) noexcept {
                return static_cast<MockMtsMaster*>(u)->online.load(std::memory_order_acquire);
            },
            [](void*, MTSClient*) noexcept { return false; },
            [](void* u, MTSClient*, char note, signed char) noexcept {
                auto* m = static_cast<MockMtsMaster*>(u);
                if ((note & 127) == 69)
                    return m->note69Hz.load(std::memory_order_acquire);
                return hba::dsp::midiToHz(static_cast<double>(note & 127));
            },
            [](void* u, MTSClient*, char note, signed char) noexcept {
                auto* m = static_cast<MockMtsMaster*>(u);
                return (note & 127) == 61 && m->filterNote61.load(std::memory_order_acquire);
            },
            [](void*, MTSClient*) noexcept { return "Mock Live"; },
            [](void*, MTSClient*, const unsigned char*, int) noexcept {},
        };
    }
};

} // namespace tuning_detail

// Runs the complete empirical microtuning suite on a synth processor prepared by `configureClean(proc)`
// (which should set a clean pitched oscillator patch with no vibrato/detune/chorus/glide/FX so the
// fundamental frequency is directly measurable from rendered audio).
template <class ProcessorT, class ConfigureClean>
void probeMicrotuning(ConfigureClean&& configureClean, double toleranceHz = 2.0) {
    using namespace tuning_detail;
    constexpr double kSr = 48000.0;
    constexpr int kTotal = 16384;
    constexpr std::size_t kSkip = 4096u;
    constexpr std::size_t kWin = 8192u;

    auto proc = std::make_unique<ProcessorT>();
    proc->prepareToPlay(kSr, 256);
    configureClean(*proc);

    // 1. 12-TET A4 = 440 Hz baseline.
    {
        const auto audio = renderSingleNote(*proc, 69, kSr, kTotal);
        const double hz = estimateFundamentalHz(audio, kSkip, kWin, kSr);
        INFO("12-TET A4=440 measured " << hz << " Hz");
        CHECK(hz == Catch::Approx(440.0).margin(toleranceHz));
    }

    // 2. A4 reference pitch parameter retunes to 432 Hz.
    {
        setHostParam(proc->state, "refPitch", 432.0f);
        const auto audio = renderSingleNote(*proc, 69, kSr, kTotal);
        const double hz = estimateFundamentalHz(audio, kSkip, kWin, kSr);
        INFO("12-TET A4=432 measured " << hz << " Hz");
        CHECK(hz == Catch::Approx(432.0).margin(toleranceHz));
        setHostParam(proc->state, "refPitch", 440.0f);
    }

    // 3. Scala 19-TET .scl produces exact 19-EDO frequencies.
    {
        REQUIRE(proc->tuning.loadSclText(k19TetScl, "19-TET").empty());
        CHECK(proc->tuning.hasLocalScala());
        CHECK(proc->tuning.activeLabel() == "19-TET");

        const double expected60 = 440.0 * std::exp2(-9.0 / 19.0); // 316.92 Hz (vs 261.63 Hz in 12-TET!)
        const double expected70 = 440.0 * std::exp2(1.0 / 19.0);  // 456.35 Hz (vs 466.16 Hz in 12-TET!)
        const auto a60 = renderSingleNote(*proc, 60, kSr, kTotal);
        const auto a70 = renderSingleNote(*proc, 70, kSr, kTotal);
        const double hz60 = estimateFundamentalHz(a60, kSkip, kWin, kSr);
        const double hz70 = estimateFundamentalHz(a70, kSkip, kWin, kSr);
        INFO("19-TET MIDI 60 measured " << hz60 << " Hz (expected " << expected60 << ")");
        INFO("19-TET MIDI 70 measured " << hz70 << " Hz (expected " << expected70 << ")");
        CHECK(hz60 == Catch::Approx(expected60).margin(toleranceHz));
        CHECK(hz70 == Catch::Approx(expected70).margin(toleranceHz));
    }

    // 4. Scala 5-limit JI .scl + .kbm: pure 5/4 & 3/2 intervals and exact silence on unmapped key 61 ('x').
    {
        REQUIRE(proc->tuning.loadSclText(kSevenNoteJiScl, "JI-7").empty());
        REQUIRE(proc->tuning.loadKbmText(kWhiteKeysKbm).empty());
        CHECK(proc->tuning.hasLocalKbm());

        // Unmapped black key MIDI 61 must produce silence.
        const auto unmapped = renderSingleNote(*proc, 61, kSr, 4096);
        float maxAbs = 0.0f;
        for (float s : unmapped)
            maxAbs = std::max(maxAbs, std::abs(s));
        INFO("Unmapped .kbm key 61 peak = " << maxAbs);
        CHECK(maxAbs < 1.0e-5f);

        // Mapped white keys E4 (64 = 5/4 * C4) and G4 (67 = 3/2 * C4).
        const double expE4 = 261.6255653 * (5.0 / 4.0);
        const double expG4 = 261.6255653 * (3.0 / 2.0);
        const auto aE4 = renderSingleNote(*proc, 64, kSr, kTotal);
        const auto aG4 = renderSingleNote(*proc, 67, kSr, kTotal);
        CHECK(estimateFundamentalHz(aE4, kSkip, kWin, kSr) == Catch::Approx(expE4).margin(toleranceHz));
        CHECK(estimateFundamentalHz(aG4, kSkip, kWin, kSr) == Catch::Approx(expG4).margin(toleranceHz));
    }

    // 5. Local Scala overrides MTS-ESP; reset returns to MTS-ESP; live master retunes a HELD note mid-flight.
    {
        MockMtsMaster master;
        master.note69Hz.store(500.0, std::memory_order_release);
        proc->tuning.setMtsProvider(master.provider());

        // Scala is still loaded, so local Scala overrides the MTS-ESP master (MIDI 69 = A4 = 5/3 * C4 = 436.04 Hz).
        const double expJiA4 = 261.6255653 * (5.0 / 3.0);
        const auto scalaWins = renderSingleNote(*proc, 69, kSr, kTotal);
        CHECK(estimateFundamentalHz(scalaWins, kSkip, kWin, kSr) == Catch::Approx(expJiA4).margin(toleranceHz));

        // Reset clears local Scala -> MTS-ESP takes over.
        proc->tuning.reset();
        CHECK_FALSE(proc->tuning.hasLocalScala());
        CHECK(proc->tuning.activeLabel() == "MTS-ESP \xc2\xb7 Mock Live");

        // Hold MIDI 69 continuously while the MTS-ESP master shifts 440 Hz -> 512 Hz mid-note (NO retrigger!).
        master.note69Hz.store(440.0, std::memory_order_release);
        proc->reset();
        constexpr int kBlock = 256;
        constexpr int kHalf = 16384;
        juce::AudioBuffer<float> buf(std::max(2, proc->getTotalNumOutputChannels()), kBlock);
        juce::MidiBuffer midi;
        std::vector<float> firstHalf, secondHalf;
        firstHalf.reserve(kHalf);
        secondHalf.reserve(kHalf);
        for (int off = 0; off < kHalf; off += kBlock) {
            buf.clear();
            midi.clear();
            if (off == 0)
                midi.addEvent(juce::MidiMessage::noteOn(1, 69, static_cast<std::uint8_t>(110)), 0);
            proc->processBlock(buf, midi);
            const float* l = buf.getReadPointer(0);
            const float* r = buf.getNumChannels() > 1 ? buf.getReadPointer(1) : l;
            for (int i = 0; i < kBlock; ++i)
                firstHalf.push_back(0.5f * (l[i] + r[i]));
        }
        // Master changes tuning mid-note while key 69 stays held!
        master.note69Hz.store(512.0, std::memory_order_release);
        for (int off = 0; off < kHalf; off += kBlock) {
            buf.clear();
            midi.clear();
            proc->processBlock(buf, midi);
            const float* l = buf.getReadPointer(0);
            const float* r = buf.getNumChannels() > 1 ? buf.getReadPointer(1) : l;
            for (int i = 0; i < kBlock; ++i)
                secondHalf.push_back(0.5f * (l[i] + r[i]));
        }
        const double hzBefore = estimateFundamentalHz(firstHalf, kSkip, kWin, kSr);
        const double hzAfter = estimateFundamentalHz(secondHalf, kSkip, kWin, kSr);
        INFO("Live MTS-ESP held note: before=" << hzBefore << " Hz, after=" << hzAfter << " Hz");
        CHECK(hzBefore == Catch::Approx(440.0).margin(toleranceHz));
        CHECK(hzAfter == Catch::Approx(512.0).margin(toleranceHz));

        proc->tuning.setMtsProvider(MtsProvider::live());
    }

    // 6. Real libMTSClient MTS SysEx (Real-Time Single-Note Tuning Change: MIDI 69 -> MIDI 72 = 523.251 Hz).
    {
        // Universal Real-Time (0x7F), Device All (0x7F), MTS (0x08), Single Note Change (0x02),
        // Program 0, 1 tuning entry: key 69 (0x45) -> semitone 72 (0x48), fraction 0x00 0x00.
        const std::array<std::uint8_t, 10> body{0x7F, 0x7F, 0x08, 0x02, 0x00, 0x01, 0x45, 0x48, 0x00, 0x00};
        const auto sysex = juce::MidiMessage::createSysExMessage(body.data(), static_cast<int>(body.size()));
        const auto audio = renderSingleNote(*proc, 69, kSr, kTotal, &sysex);
        const double hz = estimateFundamentalHz(audio, kSkip, kWin, kSr);
        INFO("Real libMTSClient MTS SysEx MIDI 69 -> C5 measured " << hz << " Hz");
        CHECK(hz == Catch::Approx(523.25113).margin(toleranceHz));
    }

    // 7. Session XML state recall preserves embedded .scl, .kbm, name, and refPitch across instances.
    {
        REQUIRE(proc->tuning.loadSclText(k19TetScl, "19-TET").empty());
        setHostParam(proc->state, "refPitch", 432.0f);
        juce::MemoryBlock blob;
        proc->getStateInformation(blob);
        REQUIRE(blob.getSize() > 0u);

        auto p2 = std::make_unique<ProcessorT>();
        p2->prepareToPlay(kSr, 256);
        p2->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
        CHECK(p2->tuning.hasLocalScala());
        CHECK(p2->tuning.activeLabel() == "19-TET");
        const auto* rp = p2->state.getParameter("refPitch");
        REQUIRE(rp != nullptr);
        CHECK(rp->convertFrom0to1(rp->getValue()) == Catch::Approx(432.0f).margin(0.1f));

        // Verify audio from the recalled instance matches 19-TET scaled by A4 = 432 Hz.
        const double exp60 = 432.0 * std::exp2(-9.0 / 19.0);
        const auto a60 = renderSingleNote(*p2, 60, kSr, kTotal);
        CHECK(estimateFundamentalHz(a60, kSkip, kWin, kSr) == Catch::Approx(exp60).margin(toleranceHz));
    }
}

} // namespace hba::host::test
