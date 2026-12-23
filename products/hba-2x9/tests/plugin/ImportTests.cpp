// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/core/wav.h>
#include <hba/dsp/control.h>
#include <hba/host/desktop_test.h>
#include <hba/host/message_thread.h>
#include <hba/host/studio_dialog.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

namespace {
struct ImportFolder {
    juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("hba-2x9-tables-" + juce::Uuid().toString());
    ImportFolder() { dir.createDirectory(); }
    ~ImportFolder() { dir.deleteRecursively(); }
    ImportFolder(const ImportFolder&) = delete;
    ImportFolder& operator=(const ImportFolder&) = delete;

    // A mono file, with the `clm ` chunk that marks a wavetable where `clm` is not empty.
    juce::File write(const juce::String& name, const std::vector<float>& samples, const juce::String& clm = {}) const {
        const auto file = dir.getChildFile(name);
        REQUIRE(hba::core::writeWavFloat(file.getFullPathName().toStdString(), samples, 1, 44100));
        if (clm.isNotEmpty()) {
            juce::FileOutputStream out(file);
            REQUIRE(out.openedOk());
            out.write("clm ", 4);
            out.writeInt(clm.length());
            out.write(clm.toRawUTF8(), static_cast<std::size_t>(clm.length()));
            if (clm.length() % 2 != 0)
                out.writeByte(0);
            const auto length = out.getPosition();
            REQUIRE(out.setPosition(4));
            out.writeInt(static_cast<int>(length - 8));
        }
        return file;
    }
};

void setReal(vl::PluginProcessor& proc, const char* key, float value) {
    auto* param = proc.state.getParameter(key);
    REQUIRE(param != nullptr);
    param->setValueNotifyingHost(param->convertTo0to1(value));
}

// Harmonics 1 to 8 of a held C1 from oscillator 1 alone, relative to the largest, and which is largest.
struct Played {
    std::array<double, 9> level{};
    int loudest = 0;
};

Played play(vl::PluginProcessor& proc, float morph) {
    for (const auto& [key, value] : std::initializer_list<std::pair<const char*, float>>{{"oscBalance", -1.0f},
                                                                                         {"subLevel", 0.0f},
                                                                                         {"noiseLevel", 0.0f},
                                                                                         {"cutoff1", 19000.0f},
                                                                                         {"res1", 0.0f},
                                                                                         {"filtEnvAmt", 0.0f},
                                                                                         {"satType", 0.0f},
                                                                                         {"lfo1Amt", 0.0f},
                                                                                         {"lfo2Amt", 0.0f},
                                                                                         {"phaserMix", 0.0f},
                                                                                         {"chorusMix", 0.0f},
                                                                                         {"delayMix", 0.0f},
                                                                                         {"reverbMix", 0.0f},
                                                                                         {"monoSubHz", 20.0f},
                                                                                         {"ampSustain", 1.0f},
                                                                                         {"ampAttack", 0.002f},
                                                                                         {"outputGain", -18.0f},
                                                                                         {"drive", 0.0f}})
        setReal(proc, key, value);
    setReal(proc, "filt1Type", static_cast<float>(vl::Filt1Type::lp12));
    setReal(proc, "filt2Type", static_cast<float>(vl::Filt2Type::bypass));
    setReal(proc, "wtMorph", morph);
    constexpr double kRate = 48000.0;
    constexpr int kFrames = 256 * 256;
    proc.prepareToPlay(kRate, 256);
    juce::AudioBuffer<float> block(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 36, 0.9f), 0);
    std::vector<double> heard;
    for (int at = 0; at < 2 * kFrames; at += 256) {
        block.clear();
        proc.processBlock(block, midi);
        midi.clear();
        if (at >= kFrames)
            for (int i = 0; i < 256; ++i)
                heard.push_back(static_cast<double>(block.getSample(0, i)));
    }
    Played out;
    double most = 0.0;
    const double hz = 440.0 * std::exp2((36.0 - 69.0) / 12.0);
    for (int k = 1; k <= 8; ++k) {
        double re = 0.0, im = 0.0;
        for (std::size_t i = 0; i < heard.size(); ++i) {
            const double window =
                0.5 - 0.5 * std::cos(hba::dsp::kTwoPi * static_cast<double>(i) / static_cast<double>(heard.size()));
            const double angle = hba::dsp::kTwoPi * hz * k * static_cast<double>(i) / kRate;
            re += heard[i] * window * std::cos(angle);
            im += heard[i] * window * std::sin(angle);
        }
        auto& level = out.level[static_cast<std::size_t>(k)];
        level = std::hypot(re, im);
        if (level > most) {
            most = level;
            out.loudest = k;
        }
    }
    for (double& level : out.level)
        level /= most;
    return out;
}

// From a sine to the first forty harmonics of a saw.
std::vector<float> sineToSaw(std::size_t cycles) {
    std::vector<float> out(cycles * 2048u);
    for (std::size_t i = 0; i < out.size(); ++i) {
        const double phase = hba::dsp::kTwoPi * static_cast<double>(i % 2048u) / 2048.0;
        const double amount = cycles > 1 ? static_cast<double>(i / 2048u) / static_cast<double>(cycles - 1u) : 0.0;
        double sum = std::sin(phase);
        for (int k = 2; k <= 40; ++k)
            sum += amount / k * std::sin(k * phase);
        out[i] = static_cast<float>(0.5 * sum);
    }
    return out;
}

std::vector<double> storedSamples(const vl::PluginProcessor& proc) {
    juce::MemoryBlock pcm;
    REQUIRE(pcm.fromBase64Encoding(proc.state.state.getProperty("HBA2X9UserWav").toString()));
    std::vector<double> out(pcm.getSize() / sizeof(std::int16_t));
    const auto* q = static_cast<const std::int16_t*>(pcm.getData());
    for (std::size_t i = 0; i < out.size(); ++i)
        out[i] = static_cast<double>(q[i]) / 32767.0;
    return out;
}
} // namespace

TEST_CASE("HBA-2X9 plays each cycle of a dropped wavetable file at the note's pitch", "[plugin][import]") {
    const hba::host::DesktopTest desktop;
    const ImportFolder files;
    for (const std::size_t cycles : {2u, 8u, 64u, 256u}) {
        for (const juce::String clm : {"", "<!>2048 01000000 wavetable (www.xferrecords.com)"}) {
            INFO(cycles << " cycles, " << (clm.isEmpty() ? "unmarked" : "marked"));
            vl::PluginProcessor proc;
            REQUIRE(proc.importUserWavFile(files.write("Table.wav", sineToSaw(cycles), clm)));
            const auto first = play(proc, 0.0f), last = play(proc, 1.0f);
            CHECK(first.loudest == 1);
            CHECK(last.loudest == 1);
            for (int k = 2; k <= 8; ++k) {
                INFO("harmonic " << k);
                CHECK(first.level[static_cast<std::size_t>(k)] < 0.01);
                CHECK(last.level[static_cast<std::size_t>(k)] == Catch::Approx(1.0 / k).epsilon(0.03));
            }

            juce::MemoryBlock session;
            proc.getStateInformation(session);
            vl::PluginProcessor restored;
            restored.setStateInformation(session.getData(), static_cast<int>(session.getSize()));
            const auto again = play(restored, 1.0f);
            for (std::size_t k = 1; k <= 8; ++k)
                CHECK(again.level[k] == Catch::Approx(last.level[k]).margin(1.0e-3));
        }
    }
}

TEST_CASE("HBA-2X9 keeps a recording a recording, and what a session stored before as it was", "[plugin][import]") {
    const hba::host::DesktopTest desktop;
    const ImportFolder files;
    vl::PluginProcessor proc;
    std::vector<float> tone(64u * 2048u);
    for (std::size_t i = 0; i < tone.size(); ++i)
        tone[i] = static_cast<float>(0.5 * std::sin(0.0157 * static_cast<double>(i)));
    REQUIRE(proc.importUserWavFile(files.write("Tone.wav", tone)));
    CHECK_FALSE(proc.userWav().cycles);

    REQUIRE(proc.importUserWavFile(files.write("Table.wav", sineToSaw(8))));
    REQUIRE(proc.userWav().cycles);
    auto before = proc.state.copyState();
    before.removeProperty("HBA2X9UserWavCycles", nullptr); // as a session saved before wavetables were told apart
    juce::MemoryBlock session;
    juce::AudioProcessor::copyXmlToBinary(*before.createXml(), session);
    vl::PluginProcessor restored;
    restored.setStateInformation(session.getData(), static_cast<int>(session.getSize()));
    CHECK_FALSE(restored.userWav().cycles);
    CHECK(storedSamples(restored) == storedSamples(proc));

    // A recording dropped over a wavetable leaves nothing of it.
    REQUIRE(proc.importUserWavFile(files.write("Tone.wav", tone)));
    CHECK_FALSE(proc.userWav().cycles);
    CHECK_FALSE(proc.state.state.hasProperty("HBA2X9UserWavCycles"));
}

TEST_CASE("HBA-2X9 shortens a long recording without folding its highs down", "[plugin][import]") {
    const hba::host::DesktopTest desktop;
    const ImportFolder files;
    constexpr double kRate = 44100.0;
    std::vector<float> samples(static_cast<std::size_t>(9.0 * kRate));
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const double t = static_cast<double>(i) / kRate;
        samples[i] = static_cast<float>(0.4 * std::sin(hba::dsp::kTwoPi * 100.0 * t) +
                                        0.4 * std::sin(hba::dsp::kTwoPi * 9001.0 * t));
    }
    vl::PluginProcessor proc;
    REQUIRE(proc.importUserWavFile(files.write("Bright.wav", samples)));
    const auto stored = storedSamples(proc);
    REQUIRE(stored.size() == 16384u);
    const double step = (8.0 * kRate - 1.0) / 16383.0; // the first 8 s
    double error = 0.0;
    for (std::size_t i = 8; i + 8 < stored.size(); ++i) {
        const double t = static_cast<double>(i) * step / kRate;
        error = std::max(error, std::abs(stored[i] - 0.4 * std::sin(hba::dsp::kTwoPi * 100.0 * t)));
    }
    CHECK(error < 0.4 * 0.001);
}

TEST_CASE("HBA-2X9 says why a dropped file did not load", "[plugin][import]") {
    const hba::host::DesktopTest desktop;
    vl::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    vl::PluginModel model(proc);
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("hba-2x9-refused-" + juce::Uuid().toString());
    REQUIRE(dir.createDirectory());
    const auto wav = [&dir](const juce::String& name, std::size_t frames, int rate) {
        const auto file = dir.getChildFile(name);
        REQUIRE(
            hba::core::writeWavFloat(file.getFullPathName().toStdString(), std::vector<float>(frames, 0.5f), 1, rate));
        return file;
    };
    const auto notAudio = dir.getChildFile("notes.wav");
    REQUIRE(notAudio.replaceWithText("not audio"));

    const std::pair<juce::File, juce::String> refused[] = {
        {notAudio, "notes.wav is not an audio file that can be read."},
        {wav("fast.wav", 4096u, 768000),
         "fast.wav has a sample rate above 384 kHz; HBA-2X9 loads files from 8 kHz to 384 kHz."},
        {wav("brief.wav", 15u, 48000), "brief.wav is too short to load."},
    };
    for (const auto& [file, reason] : refused) {
        INFO(reason);
        CHECK_FALSE(model.importUserWav(file));
        hba::host::StudioDialog* dialog = nullptr;
        REQUIRE(hba::host::runMessageThreadUntil([&] {
            dialog = dynamic_cast<hba::host::StudioDialog*>(juce::Component::getCurrentlyModalComponent());
            return dialog != nullptr;
        }));
        CHECK(dialog->getName() == "Audio file not loaded");
        CHECK(dialog->getDescription().endsWith(reason));
        CHECK(dialog->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
        REQUIRE(
            hba::host::runMessageThreadUntil([] { return juce::Component::getCurrentlyModalComponent() == nullptr; }));
    }
    CHECK(model.importUserWav(wav("Pad.wav", 48000u, 48000)));
    CHECK(juce::Component::getCurrentlyModalComponent() == nullptr);
    dir.deleteRecursively();
}
