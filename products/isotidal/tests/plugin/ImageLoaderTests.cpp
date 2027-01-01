// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ImageLoader.h"
#include "PluginModel.h"

#include <hba/core/wav.h>
#include <hba/host/message_thread.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_graphics/juce_graphics.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <memory>
#include <new>
#include <numbers>
#include <thread>
#include <vector>

TEST_CASE("Dropping PNG uses opacity and luminance, with the highest partial at the top", "[plugin][image]") {
    // Use straight RGBA bytes. A JUCE encode/decode round trip premultiplies twice, losing a level of white.
    // This 3 × 10 PNG has white at (0, 0), transparent white at (2, 0), red at (2, 8), white with alpha 128 at (2, 9).
    constexpr std::array<unsigned char, 82> encoded{
        137, 80, 78,  71,  13, 10,  26,  10, 0,   0,   0,   13,  73,  72, 68,  82,  0,   0,   0,   3,  0,
        0,   0,  10,  8,   6,  0,   0,   0,  113, 39,  228, 119, 0,   0,  0,   25,  73,  68,  65,  84, 120,
        218, 99, 248, 15,  4,  12,  64,  0,  165, 104, 14,  254, 131, 17, 140, 243, 255, 127, 3,   0,  139,
        161, 12, 117, 111, 23, 113, 153, 0,  0,   0,   0,   73,  69,  78, 68,  174, 66,  96,  130,
    };
    juce::TemporaryFile png(".png");
    REQUIRE(png.getFile().replaceWithData(encoded.data(), encoded.size()));

    const auto result = so::loadImage(png.getFile());
    INFO(result.error);
    REQUIRE(result.image);
    CHECK(result.image->name == png.getFile().getFileNameWithoutExtension().toStdString());
    CHECK(result.image->amplitude(512, 0.f) == 1.f);
    CHECK(result.image->amplitude(512, 1.f) == 0.f);
    CHECK(result.image->amplitude(2, 1.f) == Catch::Approx(.2126f).margin(.004f));
    CHECK(result.image->amplitude(1, 1.f) == Catch::Approx(.5f).margin(.004f));
}

TEST_CASE("Dropping WAV detects the second partial and rejects an overlong clip without truncation",
          "[plugin][image]") {
    juce::TemporaryFile wav(".wav");
    std::vector<float> samples(48000);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const double angle = 2 * std::numbers::pi * 123.45 * static_cast<double>(i) / 48000;
        samples[i] = static_cast<float>(.5 * std::sin(angle) + .2 * std::sin(2 * angle));
    }
    const auto path = wav.getFile().getFullPathName().toStdString();
    REQUIRE(hba::core::writeWavFloat(path, samples, 1, 48000));
    const auto result = so::loadImage(wav.getFile());
    INFO(result.error);
    REQUIRE(result.image);
    CHECK(result.image->amplitude(2, .5f) == Catch::Approx(.4f).margin(.015f));
    samples.resize(48000 * so::kMaxImageSeconds + 1);
    REQUIRE(hba::core::writeWavFloat(path, samples, 1, 48000));
    const auto rejected = so::loadImage(wav.getFile());
    CHECK_FALSE(rejected.image);
    CHECK_FALSE(rejected.error.empty());
}

TEST_CASE("A FLAC drop is read as a WAV is", "[plugin][image]") {
    juce::TemporaryFile flac(".flac");
    juce::AudioBuffer<float> tone(1, 48000);
    for (int i = 0; i < tone.getNumSamples(); ++i) {
        const double angle = 2 * std::numbers::pi * 123.45 * static_cast<double>(i) / 48000;
        tone.setSample(0, i, static_cast<float>(.5 * std::sin(angle) + .2 * std::sin(2 * angle)));
    }
    {
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream>(flac.getFile());
        auto writer = juce::FlacAudioFormat{}.createWriterFor(
            out, juce::AudioFormatWriterOptions{}.withSampleRate(48000).withNumChannels(1).withBitsPerSample(24));
        REQUIRE(writer != nullptr);
        REQUIRE(writer->writeFromAudioSampleBuffer(tone, 0, tone.getNumSamples()));
    }
    const auto result = so::loadImage(flac.getFile());
    INFO(result.error);
    REQUIRE(result.image);
    CHECK(result.image->name == flac.getFile().getFileNameWithoutExtension().toStdString());
    CHECK(result.image->amplitude(2, .5f) == Catch::Approx(.4f).margin(.015f));
}

TEST_CASE("Isotidal refuses unrecognised, damaged and over-sized pictures before import", "[plugin][image]") {
    const auto refuse = [](const juce::File& file) {
        const auto rejected = so::loadImage(file);
        CHECK_FALSE(rejected.image);
        CHECK_FALSE(rejected.error.empty());
        return rejected.error;
    };
    juce::TemporaryFile unknown(".txt");
    refuse(unknown.getFile());
    juce::TemporaryFile png(".png");
    REQUIRE(png.getFile().replaceWithText("Not a PNG"));
    refuse(png.getFile());
    constexpr std::array<unsigned char, 24> header{
        137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 1, 0, 0, 0, 1, 0, 0,
    };
    REQUIRE(png.getFile().replaceWithData(header.data(), header.size()));
    CHECK(refuse(png.getFile()).find("16 megapixels") != std::string::npos);
}

TEST_CASE("Only the newest import can replace an image, and a preset change cancels a pending drop",
          "[plugin][image]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<so::PluginProcessor>();
    so::PluginModel model(*proc);
    juce::TemporaryFile png(".png");
    {
        juce::Image image(juce::Image::RGB, 4, 4, true);
        image.setPixelAt(2, 1, juce::Colours::white);
        auto stream = png.getFile().createOutputStream();
        REQUIRE(stream != nullptr);
        REQUIRE(juce::PNGImageFormat{}.writeImageToStream(image, *stream));
    }
    juce::TemporaryFile missing(".wav");
    const auto completed = [&model] {
        const auto pending = model.importStatus();
        for (int i = 0; i < 400; ++i) {
            model.refreshVisuals();
            if (model.importStatus() != pending)
                return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return false;
    };
    SECTION("Closing the editor preserves the import and reopening applies it once") {
        auto other = std::make_unique<so::PluginProcessor>();
        so::PluginModel(*other).importFile(png.getFile());
        so::PluginModel reopened(*other);
        REQUIRE(hba::host::runMessageThreadUntil(
            [&] {
                reopened.refreshVisuals();
                return reopened.image() != nullptr;
            },
            3.0));
        reopened.undo();
        reopened.refreshVisuals();
        CHECK_FALSE(reopened.image());
    }
    SECTION("A failed analysis keeps the playing image and a new import can succeed") {
        model.importFile(png.getFile());
        REQUIRE(completed());
        const auto before = model.image();
        REQUIRE(before);
        using Import = so::PluginProcessor::ImageImport;
        proc->imageImport.analysis.emplace(
            [](const Import::Request&) -> std::shared_ptr<const Import::Result> { throw std::bad_alloc{}; });
        model.importFile(png.getFile());
        REQUIRE(completed());
        CHECK_FALSE(model.importStatus().empty());
        CHECK(model.image() == before);
        model.importFile(png.getFile());
        REQUIRE(completed());
        CHECK(model.importStatus().empty());
        CHECK_FALSE(proc->imageImport.analysis);
    }
    SECTION("A later drop or preset cancels the first drop") {
        model.importFile(missing.getFile());
        model.importFile(png.getFile());
        REQUIRE(completed());
        REQUIRE(model.importStatus().empty());
        const auto first = model.image();
        REQUIRE(first);
        model.importFile(missing.getFile());
        REQUIRE(completed());
        CHECK_FALSE(model.importStatus().empty());
        CHECK(model.image() == first);
        model.importFile(png.getFile());
        model.loadPreset(1);
        model.refreshVisuals();
        CHECK(model.importStatus().empty());
        CHECK_FALSE(model.image());
        REQUIRE(hba::host::runMessageThreadUntil(
            [&] {
                model.refreshVisuals();
                return !proc->imageImport.analysis;
            },
            3.0));
        CHECK_FALSE(model.image());
    }
}

TEST_CASE("An import lands through an Undo, Redo or A/B that leaves the image alone", "[plugin][image]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<so::PluginProcessor>();
    so::PluginModel model(*proc);
    const auto before = so::analysePixels("Before", std::array{1.f, .7f, .2f, .1f}, 2, 2).image;
    REQUIRE(before);
    model.setImage(before);
    const auto turn = [&model](float width) {
        model.begin(so::ParamId::width);
        model.set(so::ParamId::width, width);
        model.end(so::ParamId::width);
    };
    juce::TemporaryFile wav(".wav");
    std::vector<float> samples(48000);
    for (std::size_t i = 0; i < samples.size(); ++i)
        samples[i] = static_cast<float>(.5 * std::sin(2 * std::numbers::pi * 123.45 * static_cast<double>(i) / 48000));
    REQUIRE(hba::core::writeWavFloat(wav.getFile().getFullPathName().toStdString(), samples, 1, 48000));
    const auto imported = [&] {
        return hba::host::runMessageThreadUntil(
            [&] {
                model.refreshVisuals();
                return model.importStatus().empty();
            },
            20.0);
    };

    SECTION("Undo and Redo of a knob") {
        turn(.3f);
        model.importFile(wav.getFile());
        model.undo();
        model.redo();
        REQUIRE(imported());
        CHECK(model.image() != before);
    }
    SECTION("A/B with one image on both sides") {
        model.toggleAB();
        model.toggleAB();
        model.importFile(wav.getFile());
        model.toggleAB();
        REQUIRE(imported());
        CHECK(model.image() != before);
    }
    SECTION("Undo of the image itself drops the import") {
        model.importFile(wav.getFile());
        model.undo();
        REQUIRE(imported());
        CHECK_FALSE(model.image());
    }
}

TEST_CASE("Undoing an image replacement ramps into the recalled spectrum on a held note", "[plugin][image]") {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto band = [](int row) {
        std::array<float, 10> pixels{};
        pixels[static_cast<std::size_t>(row)] = 1.f;
        return so::analysePixels("Band", pixels, 1, 10).image;
    };
    const auto low = band(8), high = band(5);
    REQUIRE(low);
    REQUIRE(high);
    const auto play = [&](bool undo) {
        auto proc = std::make_unique<so::PluginProcessor>();
        so::PluginModel model(*proc);
        proc->modulation.setRoutes({});
        model.set(so::ParamId::quality, 0.f);
        model.set(so::ParamId::ampAttack, 1.f);
        model.set(so::ParamId::ampSustain, 1.f);
        model.set(so::ParamId::cutoff, 18000.f);
        model.set(so::ParamId::highpass, 20.f);
        model.set(so::ParamId::fltEnvAmt, 0.f);
        model.setImage(low);
        model.setImage(high);
        proc->prepareToPlay(48000., 128);
        juce::AudioBuffer<float> audio(2, 128);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 40, .8f), 0);
        for (int i = 0; i < 8; ++i)
            proc->processBlock(audio, midi);
        if (undo)
            model.undo();
        REQUIRE(model.image() == (undo ? low : high));
        proc->processBlock(audio, midi);
        std::array<float, 128> out{};
        std::copy_n(audio.getReadPointer(0), out.size(), out.begin());
        return out;
    };
    const auto steady = play(false), switched = play(true);
    CHECK(steady.front() == Catch::Approx(switched.front()).margin(1.e-6f));
    float difference = 0.f;
    for (std::size_t i = 32; i < steady.size(); ++i)
        difference = std::max(difference, std::abs(steady[i] - switched[i]));
    CHECK(difference > .005f);
}

TEST_CASE("A damaged image rejects the entire preset or session, preserving the playing state", "[plugin][image]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<so::PluginProcessor>();
    so::PluginModel model(*proc);
    so::Preset preset;
    preset.image = so::analysePixels("Colour", std::array{1.f, .7f, .2f, .1f}, 2, 2).image;
    REQUIRE(preset.image);
    const auto encoded = so::serializeImage(*preset.image);
    auto text = so::serializePreset(preset);
    const auto offset = text.find(encoded);
    REQUIRE(offset != std::string::npos);
    text[offset + 200] = '!';
    std::string error;
    CHECK_FALSE(so::parsePreset(text, &error));
    CHECK_FALSE(error.empty());

    model.setImage(preset.image);
    juce::MemoryBlock data;
    proc->getStateInformation(data);
    const auto xml = juce::AudioProcessor::getXmlFromBinary(data.getData(), static_cast<int>(data.getSize()));
    REQUIRE(xml != nullptr);
    xml->setAttribute("spectralImage", "damaged");
    juce::AudioProcessor::copyXmlToBinary(*xml, data);
    model.clearImage();
    model.set(so::ParamId::width, .123f);
    const auto before = model.get(so::ParamId::width);
    proc->setStateInformation(data.getData(), static_cast<int>(data.getSize()));
    CHECK(model.get(so::ParamId::width) == before);
    CHECK_FALSE(model.image());
}
