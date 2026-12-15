// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/core/wav.h>
#include <hba/host/audio_file_loader.h>
#include <hba/host/audio_files.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <memory>
#include <numbers>
#include <set>
#include <string>
#include <vector>

namespace {

struct TempFolder {
    juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("hba-audio-file-loader-" + juce::Uuid().toString());
    TempFolder() { dir.createDirectory(); }
    ~TempFolder() { dir.deleteRecursively(); }
};

float tone(int channel, int frame) {
    return 0.25f * static_cast<float>(channel + 1) *
           static_cast<float>(std::sin(2.0 * std::numbers::pi * 441.0 * frame / 44100.0));
}

juce::AudioBuffer<float> tones(int channels, int frames) {
    juce::AudioBuffer<float> audio(channels, frames);
    for (int ch = 0; ch < channels; ++ch)
        for (int i = 0; i < frames; ++i)
            audio.setSample(ch, i, tone(ch, i));
    return audio;
}

// Writes `audio` through the JUCE format `format` (16-bit where it has a bit depth), as a product's user would.
juce::File writeWith(std::unique_ptr<juce::AudioFormat> format, const juce::File& file,
                     const juce::AudioBuffer<float>& audio, double rate, int quality = 0) {
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream>(file);
    const auto options = juce::AudioFormatWriterOptions{}
                             .withSampleRate(rate)
                             .withNumChannels(audio.getNumChannels())
                             .withBitsPerSample(16)
                             .withQualityOptionIndex(quality);
    auto writer = format->createWriterFor(out, options);
    REQUIRE(writer != nullptr);
    REQUIRE(writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()));
    writer.reset();
    return file;
}

juce::File writeFloatWav(const juce::File& file, const std::vector<float>& interleaved, int channels, int rate) {
    REQUIRE(hba::core::writeWavFloat(file.getFullPathName().toStdString(), interleaved, channels, rate));
    return file;
}

double rms(const std::vector<float>& x) {
    double sum = 0.0;
    for (const float s : x)
        sum += static_cast<double>(s) * s;
    return std::sqrt(sum / static_cast<double>(x.size()));
}

} // namespace

TEST_CASE("The loader decodes WAV, AIFF and FLAC exactly and Ogg Vorbis closely, with their rate and name",
          "[plugin][audio-file]") {
    TempFolder temp;
    const auto audio = tones(2, 4410);
    const auto check = [&audio](const juce::File& file, float tolerance) {
        INFO(file.getFileName());
        const auto loaded = hba::host::loadAudioFile(file);
        REQUIRE(loaded.ok());
        CHECK(loaded.audio.sampleRate == 44100.0);
        CHECK(loaded.audio.name == "Tone");
        REQUIRE(loaded.audio.channels.size() == 2u);
        REQUIRE(loaded.audio.frames() == 4410u);
        float worst = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 4410; ++i)
                worst = std::max(
                    worst, std::abs(loaded.audio.channels[static_cast<std::size_t>(ch)][static_cast<std::size_t>(i)] -
                                    audio.getSample(ch, i)));
        CHECK(worst <= tolerance);
    };
    const float lsb = 1.0f / 32768.0f;
    check(writeWith(std::make_unique<juce::WavAudioFormat>(), temp.dir.getChildFile("Tone.wav"), audio, 44100.0), lsb);
    check(writeWith(std::make_unique<juce::AiffAudioFormat>(), temp.dir.getChildFile("Tone.aiff"), audio, 44100.0),
          lsb);
    check(writeWith(std::make_unique<juce::FlacAudioFormat>(), temp.dir.getChildFile("Tone.flac"), audio, 44100.0),
          lsb);

    // Vorbis is lossy and its length is the encoder's: the tone's level is what survives.
    const auto ogg =
        hba::host::loadAudioFile(writeWith(std::make_unique<juce::OggVorbisAudioFormat>(),
                                           temp.dir.getChildFile("Tone.ogg"), tones(2, 44100), 44100.0, 8));
    REQUIRE(ogg.ok());
    CHECK(ogg.audio.sampleRate == 44100.0);
    CHECK(ogg.audio.frames() >= 44000u);
    CHECK(rms(ogg.audio.channels[0]) == Catch::Approx(0.25 / std::numbers::sqrt2).epsilon(0.05));
    CHECK(rms(ogg.audio.channels[1]) == Catch::Approx(0.5 / std::numbers::sqrt2).epsilon(0.05));
}

TEST_CASE("A drop and a file chooser take every file the loader decodes on every system, and no other",
          "[plugin][audio-file]") {
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::set<std::string> everywhere;
    for (auto* format : formats) {
#if JUCE_MAC || JUCE_IOS
        if (dynamic_cast<juce::CoreAudioFormat*>(format) != nullptr)
            continue;
#endif
#if JUCE_WINDOWS && JUCE_USE_WINDOWS_MEDIA_FORMAT
        if (dynamic_cast<juce::WindowsMediaAudioFormat*>(format) != nullptr)
            continue;
#endif
        for (const auto& extension : format->getFileExtensions())
            everywhere.insert(extension.toLowerCase().toStdString());
    }
    const std::set<std::string> listed(hba::host::kAudioFileExtensions.begin(), hba::host::kAudioFileExtensions.end());
    INFO("hba::host::kAudioFileExtensions (hba/host/audio_files.h) lists exactly the extensions of the formats "
         "registerBasicFormats registers on macOS, Windows and Linux alike: add or remove the ones named here");
    CHECK(listed == everywhere);
    for (const auto& extension : listed) {
        INFO(extension);
        CHECK(formats.findFormatForFileExtension(extension) != nullptr);
        CHECK(hba::host::isAudioFile("Tone" + extension));
    }
}

TEST_CASE("The loader folds every channel to their mean, and gives a mono file's one channel as both sides",
          "[plugin][audio-file]") {
    TempFolder temp;
    const auto three = writeWith(std::make_unique<juce::WavAudioFormat>(), temp.dir.getChildFile("Three.wav"),
                                 tones(3, 1000), 48000.0);
    const auto folded = hba::host::loadAudioFile(three, {.mono = true});
    REQUIRE(folded.ok());
    REQUIRE(folded.audio.channels.size() == 1u);
    for (int i = 0; i < 1000; ++i)
        CHECK(folded.audio.channels[0][static_cast<std::size_t>(i)] ==
              Catch::Approx((tone(0, i) + tone(1, i) + tone(2, i)) / 3.0f).margin(3.0e-5));

    // Not folded, a file of more than two channels gives its first two.
    const auto firstTwo = hba::host::loadAudioFile(three);
    REQUIRE(firstTwo.ok());
    REQUIRE(firstTwo.audio.channels.size() == 2u);
    CHECK(firstTwo.audio.channels[1][250] == Catch::Approx(tone(1, 250)).margin(3.0e-5));

    const auto mono =
        writeWith(std::make_unique<juce::WavAudioFormat>(), temp.dir.getChildFile("Mono.wav"), tones(1, 1000), 48000.0);
    const auto both = hba::host::loadAudioFile(mono);
    REQUIRE(both.ok());
    REQUIRE(both.audio.channels.size() == 2u);
    CHECK(both.audio.channels[0] == both.audio.channels[1]);
    CHECK(both.audio.channels[0][250] == Catch::Approx(tone(0, 250)).margin(3.0e-5));
}

TEST_CASE("The loader reads no more than its maximum length, and a long file in pieces", "[plugin][audio-file]") {
    TempFolder temp;
    std::vector<float> ramp(100000);
    for (std::size_t i = 0; i < ramp.size(); ++i)
        ramp[i] = static_cast<float>(i) / 100000.0f;
    const auto file = writeFloatWav(temp.dir.getChildFile("Ramp.wav"), ramp, 1, 10000);

    const auto whole = hba::host::loadAudioFile(file);
    REQUIRE(whole.ok());
    CHECK(whole.audio.channels[0] == ramp); // past several pieces, nothing dropped or repeated

    const auto seconds = hba::host::loadAudioFile(file, {.maxSeconds = 2.5});
    REQUIRE(seconds.ok());
    CHECK(seconds.audio.frames() == 25000u);
    CHECK(seconds.audio.channels[0].back() == ramp[24999]);

    const auto frames = hba::host::loadAudioFile(file, {.maxSeconds = 2.5, .maxFrames = 300});
    REQUIRE(frames.ok());
    CHECK(frames.audio.frames() == 300u);

    // A limit past the file's end is the file.
    CHECK(hba::host::loadAudioFile(file, {.maxSeconds = 60.0}).audio.frames() == ramp.size());
}

TEST_CASE("The loader reads NaN and infinite samples as silence", "[plugin][audio-file]") {
    TempFolder temp;
    std::vector<float> poison(2 * 64, 0.5f);
    poison[10] = std::numeric_limits<float>::quiet_NaN();
    poison[21] = std::numeric_limits<float>::infinity();
    poison[40] = -std::numeric_limits<float>::infinity();
    const auto file = writeFloatWav(temp.dir.getChildFile("Poison.wav"), poison, 2, 48000);

    const auto stereo = hba::host::loadAudioFile(file);
    REQUIRE(stereo.ok());
    CHECK(stereo.audio.channels[0][5] == 0.0f);
    CHECK(stereo.audio.channels[1][10] == 0.0f);
    CHECK(stereo.audio.channels[0][20] == 0.0f);
    CHECK(stereo.audio.channels[0][6] == 0.5f);

    const auto mono = hba::host::loadAudioFile(file, {.mono = true});
    REQUIRE(mono.ok());
    CHECK(mono.audio.channels[0][5] == 0.25f);
    CHECK(mono.audio.channels[0][6] == 0.5f);
    for (const float s : mono.audio.channels[0])
        CHECK(std::isfinite(s));
}

TEST_CASE("The loader says why a missing, empty, corrupt or implausible file does not load", "[plugin][audio-file]") {
    TempFolder temp;
    const auto refused = [](const juce::File& file) {
        const auto result = hba::host::loadAudioFile(file);
        CHECK_FALSE(result.ok());
        CHECK(result.audio.channels.empty());
        CHECK(juce::String(result.error).startsWith(file.getFileName()));
        return result.error;
    };

    refused(temp.dir.getChildFile("Missing.wav"));

    const auto empty = writeFloatWav(temp.dir.getChildFile("Empty.wav"), {}, 2, 48000);
    CHECK(refused(empty).find("no audio") != std::string::npos);

    const auto garbage = temp.dir.getChildFile("Garbage.wav");
    REQUIRE(garbage.replaceWithText("this is not a RIFF file, whatever its name says"));
    refused(garbage);

    const auto truncatedHeader = temp.dir.getChildFile("Header.wav");
    REQUIRE(
        truncatedHeader.replaceWithData("RIFF\x24\x00\x00\x00WAVEfmt \x10\x00\x00\x00\x01\x00\x00\x00\x00\x00", 26));
    refused(truncatedHeader);

    const auto slow = writeFloatWav(temp.dir.getChildFile("Slow.wav"), std::vector<float>(512, 0.1f), 1, 4000);
    CHECK(refused(slow).find("sample rate") != std::string::npos);

    const auto wide = writeFloatWav(temp.dir.getChildFile("Wide.wav"), std::vector<float>(65 * 16, 0.1f), 65, 48000);
    CHECK(refused(wide).find("channels") != std::string::npos);
    const auto widest =
        writeFloatWav(temp.dir.getChildFile("Widest.wav"), std::vector<float>(64 * 16, 0.1f), 64, 48000);
    CHECK(hba::host::loadAudioFile(widest, {.mono = true}).ok());
}
