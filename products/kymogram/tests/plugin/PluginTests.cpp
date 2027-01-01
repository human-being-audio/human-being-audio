// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PartialState.h"
#include "PluginEditor.h"
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/host/held_touch_probe.h>
#include <hba/host/test/mpe_probe.h>
#include <hba/core/wav.h>
#include <hba/host/model_edits.h>
#include <hba/host/message_thread.h>
#include <hba/host/render_quality_probe.h>
#include <hba/host/test/tuning_probe.h>
#include <hba/host/wheel_export_probe.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <numbers>
#include <string>
#include <thread>
#include <vector>

namespace {
// A short loop on disk: a decaying 220 Hz saw struck four times, for the import tests.
juce::File writeTestLoop(const juce::String& name) {
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(name);
    file.deleteFile();
    constexpr double kRate = 44100.0;
    constexpr int kFrames = 66150; // 1.5 s
    juce::AudioBuffer<float> buf(2, kFrames);
    for (int i = 0; i < kFrames; ++i) {
        const double t = static_cast<double>(i) / kRate;
        const double since = std::fmod(t, 0.375);
        const double phase = std::fmod(220.0 * t, 1.0);
        const auto v = static_cast<float>(0.6 * std::exp(-since * 6.0) * (2.0 * phase - 1.0));
        buf.setSample(0, i, v);
        buf.setSample(1, i, v * 0.9f);
    }
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream>(file);
    auto writer = wav.createWriterFor(
        out, juce::AudioFormatWriterOptions{}.withSampleRate(kRate).withNumChannels(2).withBitsPerSample(24));
    REQUIRE(writer != nullptr);
    REQUIRE(writer->writeFromAudioSampleBuffer(buf, 0, kFrames));
    return file;
}

bool waitForLoads(const vn::SampleStore& store, std::uint32_t loads) {
    for (int tries = 0; tries < 400 && store.loads() < loads; ++tries)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    return store.loads() >= loads;
}

struct GuiSession {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<vn::PluginProcessor> proc = std::make_unique<vn::PluginProcessor>();
    GuiSession() { proc->prepareToPlay(48000.0, 256); }
};

struct SongTempo final : juce::AudioPlayHead {
    double bpm = 120.0;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info;
        info.setBpm(bpm);
        info.setPpqPosition(0.0);
        info.setIsPlaying(true);
        return info;
    }
};
} // namespace

TEST_CASE("Kymogram exposes musical controls, honest latency, and stereo/mono synth buses", "[plugin]") {
    GuiSession s;
    auto& p = *s.proc;
    int automatable = 0;
    for (auto* param : p.getParameters())
        if (param->isAutomatable())
            ++automatable;
    REQUIRE(automatable == vn::kAutomatableCount + hba::core::kDepthSlots);
    REQUIRE(p.getLatencySamples() == vn::Engine::latencyForOversampling(2));
    REQUIRE(p.acceptsMidi());
    REQUIRE_FALSE(p.producesMidi());
    REQUIRE(p.getTailLengthSeconds() > 0.05);

    // Host-typed parameter text parsing round-trips cleanly via getValueForText().
    auto* clock = dynamic_cast<juce::RangedAudioParameter*>(p.state.getParameter("dacClock"));
    REQUIRE(clock != nullptr);
    const float norm16k = clock->getValueForText("16k");
    REQUIRE(std::abs(clock->convertFrom0to1(norm16k) - 16000.0f) < 20.0f);

    auto* release = dynamic_cast<juce::RangedAudioParameter*>(p.state.getParameter("ampRelease"));
    REQUIRE(release != nullptr);
    const float norm240 = release->getValueForText("240 ms");
    REQUIRE(std::abs(release->convertFrom0to1(norm240) - 240.0f) < 2.0f);

    juce::AudioProcessor::BusesLayout stereo;
    stereo.outputBuses.add(juce::AudioChannelSet::stereo());
    REQUIRE(p.isBusesLayoutSupported(stereo));

    juce::AudioProcessor::BusesLayout mono;
    mono.outputBuses.add(juce::AudioChannelSet::mono());
    REQUIRE(p.isBusesLayoutSupported(mono));
}

TEST_CASE("Kymogram state recalls parameters, routes, curves, MPE, and renderQuality", "[plugin]") {
    GuiSession s;
    auto& p1 = *s.proc;
    vn::PluginModel m1(p1);

    m1.begin(vn::ParamId::dacClock);
    m1.set(vn::ParamId::dacClock, 11025.0f);
    m1.end(vn::ParamId::dacClock);

    m1.begin(vn::ParamId::zMorph);
    m1.set(vn::ParamId::zMorph, 0.54f);
    m1.end(vn::ParamId::zMorph);

    p1.mpe.set(true);
    p1.renderQuality.set(2);

    const auto edits = hba::host::editModel(m1);
    REQUIRE(hba::host::missingEdits(m1, edits).empty());

    juce::MemoryBlock stateBytes;
    p1.getStateInformation(stateBytes);
    REQUIRE(stateBytes.getSize() > 100u);

    auto p2 = std::make_unique<vn::PluginProcessor>();
    p2->prepareToPlay(48000.0, 256);
    p2->setStateInformation(stateBytes.getData(), static_cast<int>(stateBytes.getSize()));
    CHECK(hba::host::missingEdits(vn::PluginModel(*p2), edits).empty());

    REQUIRE(std::abs(p2->currentParams()[vn::ParamId::dacClock] - 11025.0f) < 15.0f);
    REQUIRE(std::abs(p2->currentParams()[vn::ParamId::zMorph] - 0.54f) < 0.01f);
    REQUIRE(p2->mpe.on());
    REQUIRE(p2->renderQuality.step() == 2);
}

TEST_CASE("Kymogram MIDI Learn refuses CC1, CC64, CC74 and learns musical controls cleanly", "[plugin]") {
    GuiSession s;
    auto& learn = s.proc->midiLearn();
    REQUIRE_FALSE(learn.table().learnable(hba::core::kModWheelCc.cc));
    REQUIRE_FALSE(learn.table().learnable(hba::core::kSustainCc.cc));
    REQUIRE_FALSE(learn.table().learnable(hba::core::kSlideCc.cc));
    REQUIRE(learn.table().learnable(21));
}

TEST_CASE("Kymogram RenderQuality switches cleanly between live and offline bounce", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto make = [] { return std::make_unique<vn::PluginProcessor>(); };

    hba::host::BounceSetup setup;
    setup.liveStep = 0; // 1x live
    setup.frames = 16384;
    setup.note = 81; // A5 (880 Hz): the preamp and the filter's drive alias audibly at 1x
    setup.patch = [](juce::AudioProcessor& proc) {
        hba::host::setParameter(proc, "source", 1.0f); // Spectral Metal
        hba::host::setParameter(proc, "dacClock", 48000.0f);
        hba::host::setParameter(proc, "preamp", 0.9f);
        hba::host::setParameter(proc, "zDrive", 0.8f);
        hba::host::setParameter(proc, "busDrive", 0.6f);
        hba::host::setParameter(proc, "chorusMix", 0.0f);
        hba::host::setParameter(proc, "delayMix", 0.0f);
        hba::host::setParameter(proc, "roomMix", 0.0f);
        hba::host::setParameter(proc, "ampAttack", 2.0f);
    };

    const double f0 = 440.0 * std::pow(2.0, (static_cast<double>(setup.note) - 69.0) / 12.0);
    const auto found = hba::host::compareRenderQuality(make, setup, /*onRender=*/2, f0, 4096);
    REQUIRE(found.finite);
    REQUIRE(found.liveUntouched);
    REQUIRE(found.asLiveBouncesLive);
    REQUIRE(found.bounceIsThatStep);
    REQUIRE(found.switchesBack);
    REQUIRE(found.liveLatency == 0);
    REQUIRE(found.bounceLatency == vn::Engine::latencyForOversampling(4));
    REQUIRE(found.differenceDb > -90.0);

    const auto session = hba::host::checkRenderQualitySession(make, /*step=*/2);
    REQUIRE(session.restored == 2);
    REQUIRE(session.oldSession == hba::core::kRenderAsLive);
}

TEST_CASE("Kymogram Bouncer renders stereo drag-out WAV stem cleanly", "[plugin]") {
    GuiSession s;
    vn::BounceRequest req;
    req.params = s.proc->currentParams();
    req.routes = s.proc->modulation.routes();
    req.curves = s.proc->curves.all();
    req.sampleRate = 48000.0;
    req.bpm = 128.0;
    req.oversampling = 1;
    REQUIRE(s.proc->bouncer.start(req, "Init"));

    for (int tries = 0; tries < 200 && s.proc->bouncer.state() == vn::ui::BounceState::rendering; ++tries)
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    REQUIRE(s.proc->bouncer.state() == vn::ui::BounceState::ready);
    const auto file = s.proc->bouncer.file();
    REQUIRE(file.existsAsFile());
    REQUIRE(file.getSize() > 4096);
    file.deleteFile();
}

TEST_CASE("A dragged-out WAV plays the sound's own tail and ends at zero", "[plugin][bounce]") {
    constexpr int kHoldFrames = 96000; // a bar at 120 BPM
    vn::BounceRequest req;
    req.oversampling = 1;
    const auto never = [] { return false; };
    const auto frames = [](const std::vector<float>& audio) { return static_cast<int>(audio.size() / 2); };
    const auto peakOver = [](const std::vector<float>& audio, int from, int to) {
        float peak = 0.0f;
        for (auto i = static_cast<std::size_t>(from) * 2u; i < static_cast<std::size_t>(to) * 2u; ++i)
            peak = std::max(peak, std::abs(audio[i]));
        return peak;
    };

    SECTION("a macro can stretch a 100 ms release, and a cancelled render is empty") {
        CHECK(vn::renderBounce(req, [] { return true; }).empty());
        req.params[vn::ParamId::ampRelease] = 100.0f;
        req.params[vn::ParamId::macro1] = 1.0f;
        const int plain = frames(vn::renderBounce(req, never));
        req.routes[0] = vn::Matrix::route(vn::ModSource::macro1, vn::ParamId::ampRelease, 1.0f);
        const auto audio = vn::renderBounce(req, never);
        CHECK(frames(audio) > plain + 24000);
        CHECK(peakOver(audio, plain, plain + 2400) > 1.0e-3f);
        CHECK(audio.back() == 0.0f);
    }

    SECTION("a long delay is kept for eight seconds and faded, not chopped") {
        req.params[vn::ParamId::delayMix] = 0.6f;
        req.params[vn::ParamId::delayTone] = 1.0f;
        req.params[vn::ParamId::delayFeedback] = 0.95f;
        const auto audio = vn::renderBounce(req, never);
        const int n = frames(audio);
        REQUIRE(n == kHoldFrames + 8 * 48000);
        const float before = peakOver(audio, n - 48000, n - 24000);
        REQUIRE(before > 1.0e-3f);
        CHECK(peakOver(audio, n - 256, n) < 0.01f * before);
        CHECK(audio[audio.size() - 2u] == 0.0f);
        CHECK(audio[audio.size() - 1u] == 0.0f);
    }

    SECTION("the factory's longest sounds die away before their files end") {
        for (const std::string stem : {"50-ice-cathedral", "55-reverse-ghost", "67-velour-swell"}) {
            std::string error;
            const auto file = juce::File(VN_PRESET_DIR).getChildFile(juce::String(stem) + ".json");
            const auto preset = vn::parsePreset(file.loadFileAsString().toStdString(), &error);
            INFO(stem << " " << error);
            REQUIRE(preset.has_value());
            req.params = preset->params;
            req.routes = preset->routes;
            req.curves = preset->curves;
            const auto audio = vn::renderBounce(req, never);
            const int n = frames(audio);
            CHECK(peakOver(audio, n - 960, n) < 0.001f * peakOver(audio, 0, n));
            CHECK(audio.back() == 0.0f);
        }
    }
}

TEST_CASE("A dragged-out WAV holds a One Shot slice to its end, however long it plays", "[plugin][bounce]") {
    constexpr double kRate = 48000.0;
    std::vector<float> tone(static_cast<std::size_t>(12.0 * 44100.0));
    for (std::size_t i = 0; i < tone.size(); ++i)
        tone[i] = static_cast<float>(0.6 * std::sin(2.0 * std::numbers::pi * 330.0 * static_cast<double>(i) / 44100.0));
    const std::shared_ptr<const vn::SampleData> sample = vn::buildUserSample(tone, 44100.0, "tone", nullptr);

    vn::BounceRequest req;
    req.oversampling = 1;
    req.userSample = sample;
    req.params[vn::ParamId::source] = static_cast<float>(vn::kUserSource);
    req.params[vn::ParamId::playMode] = static_cast<float>(vn::PlayMode::slice);
    req.params[vn::ParamId::sliceTrigger] = static_cast<float>(vn::SliceTrigger::oneShot);
    req.params[vn::ParamId::timeMode] = static_cast<float>(vn::TimeMode::stretch);
    req.params[vn::ParamId::ampRelease] = 50.0f;
    req.params[vn::ParamId::ampSustain] = 1.0f;
    req.params[vn::ParamId::chorusMix] = 0.0f;
    req.params[vn::ParamId::delayMix] = 0.0f;
    req.params[vn::ParamId::roomMix] = 0.0f;
    const auto never = [] { return false; };

    // The file's eight slices played by hand, each key lifted as the next is struck, until none sounds.
    struct Heard {
        std::vector<float> audio;
        std::size_t last = 0;
    };
    const auto byHand = [&] {
        vn::Engine engine;
        engine.prepare(kRate, 256);
        engine.setRoutes(req.routes);
        engine.setModCurves(req.curves);
        engine.setOversamplingOverride(1);
        engine.setUserSample(sample, 1);
        engine.setNonRealtime(true);
        engine.setNoteParams(req.params);
        Heard heard;
        std::array<float, 256> l{}, r{};
        const auto play = [&](int frames) {
            while (frames > 0) {
                const int n = std::min(frames, 256);
                const double ppq = static_cast<double>(heard.audio.size()) * 2.0 / kRate;
                engine.process(req.params, {req.bpm, ppq, true}, {}, l.data(), r.data(), n);
                heard.audio.insert(heard.audio.end(), l.begin(), l.begin() + n);
                frames -= n;
            }
        };
        for (int slice = 0; slice < 8; ++slice) {
            engine.noteOn(vn::kSliceBaseNote + slice, 0.88f);
            play(12000);
            engine.noteOff(vn::kSliceBaseNote + slice);
        }
        play(20 * 48000);
        for (std::size_t i = 0; i < heard.audio.size(); ++i)
            if (std::abs(heard.audio[i]) > 1.0e-3f)
                heard.last = i;
        return heard;
    };

    // The furthest the file strays from what was heard, up to its last sound.
    const auto apart = [](const Heard& heard, const std::vector<float>& file) {
        REQUIRE(file.size() / 2u > heard.last);
        float most = 0.0f;
        for (std::size_t i = 0; i <= heard.last; ++i)
            most = std::max(most, std::abs(heard.audio[i] - file[i * 2u]));
        return most;
    };
    const auto slicesOf = [&](double seconds) {
        return static_cast<float>((sample->sliceEnd(0) - sample->sliceStart(0)) / sample->rate / seconds);
    };

    // Gated, the last slice ends with its key and keeps the whole of its release.
    req.params[vn::ParamId::timeSpeed] = slicesOf(3.0);
    req.params[vn::ParamId::sliceTrigger] = static_cast<float>(vn::SliceTrigger::gate);
    CHECK(apart(byHand(), vn::renderBounce(req, never)) < 1.0e-6f);
    req.params[vn::ParamId::sliceTrigger] = static_cast<float>(vn::SliceTrigger::oneShot);

    for (const double seconds : {3.0, 12.0}) {
        req.params[vn::ParamId::timeSpeed] = slicesOf(seconds);
        req.routes = {};
        req.params[vn::ParamId::delayMix] = 0.0f;
        const auto heard = byHand();
        const auto file = vn::renderBounce(req, never);
        const std::size_t frames = file.size() / 2u;
        INFO("slices of " << seconds << " s: heard for " << static_cast<double>(heard.last) / kRate << " s, a file of "
                          << static_cast<double>(frames) / kRate << " s");
        REQUIRE(static_cast<double>(heard.last) / kRate == Catch::Approx(1.75 + seconds).margin(0.1 * seconds));
        CHECK(apart(heard, file) < 1.0e-6f);
        CHECK(file.back() == 0.0f);
        CHECK(static_cast<double>(frames - heard.last) / kRate < 0.1 * seconds + 0.2);

        // A macro at rest that could slow the slices to a stop adds no silence.
        req.routes[0] = vn::Matrix::route(vn::ModSource::macro1, vn::ParamId::timeSpeed, -1.0f);
        CHECK(vn::renderBounce(req, never).size() == file.size());

        // A delay that would ring on is kept for eight seconds from the end of the last slice.
        req.routes = {};
        req.params[vn::ParamId::delayMix] = 0.6f;
        req.params[vn::ParamId::delayFeedback] = 0.95f;
        const double release = 0.05 + 0.05; // Release, and the margin the engine adds
        CHECK(static_cast<double>(vn::renderBounce(req, never).size() / 2u) / kRate ==
              Catch::Approx(static_cast<double>(frames) / kRate - release + 8.0).margin(0.001));
    }
}

TEST_CASE("A dragged-out WAV plays at the song's tempo, slow or fast", "[plugin][bounce]") {
    vn::BounceRequest req;
    req.oversampling = 1;
    req.params[vn::ParamId::mod1On] = 1.0f;
    req.params[vn::ParamId::mod1Depth] = 1.0f;
    req.params[vn::ParamId::delayMix] = 0.5f;
    req.params[vn::ParamId::roomMix] = 0.0f;
    req.routes[0] = vn::Matrix::route(vn::ModSource::mod1, vn::ParamId::zFreq, 1.0f);
    for (const double bpm : {20.0, 50.0, 120.0, 250.0, 400.0}) {
        INFO(bpm << " bpm");
        req.bpm = bpm;
        const auto file = vn::renderBounce(req, [] { return false; });

        vn::Engine song;
        song.prepare(req.sampleRate, 256);
        song.setRoutes(req.routes);
        song.setModCurves(req.curves);
        song.setOversamplingOverride(1);
        song.setNoteParams(req.params);
        song.noteOn(48, 0.86f);
        song.noteOn(55, 0.78f);
        song.noteOn(58, 0.76f);
        song.noteOn(62, 0.78f);
        std::array<float, 256> l{}, r{};
        float apart = 0.0f;
        for (int pos = 0; pos + 256 <= 72000; pos += 256) {
            song.process(req.params, {bpm, pos * bpm / 60.0 / req.sampleRate, true}, {}, l.data(), r.data(), 256);
            for (std::size_t i = 0; i < 256u; ++i)
                apart = std::max(apart, std::abs(l[i] - file[(static_cast<std::size_t>(pos) + i) * 2u]));
        }
        CHECK(apart < 1.0e-6f);
    }
}

TEST_CASE("A finished WAV is dropped once the host changes the sound or tempo, and made again if its file is gone",
          "[plugin][bounce]") {
    GuiSession s;
    vn::PluginModel model(*s.proc);
    const auto finish = [&model] {
        for (int tries = 0; tries < 400 && model.bounceState() == vn::ui::BounceState::rendering; ++tries)
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        return model.bounceState() == vn::ui::BounceState::ready;
    };
    model.prepareWavBounce(true);
    REQUIRE(finish());
    const auto first = s.proc->bouncer.file();
    hba::host::setParameter(*s.proc, "zFreq", 0.4f);
    CHECK(model.bounceState() == vn::ui::BounceState::idle);

    model.prepareWavBounce(false);
    REQUIRE(finish());
    const auto second = s.proc->bouncer.file();
    CHECK(second != first);
    model.prepareWavBounce(false);
    CHECK(s.proc->bouncer.file() == second);

    SongTempo song;
    song.bpm = 90.0;
    s.proc->setPlayHead(&song);
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    s.proc->processBlock(audio, midi);
    CHECK(model.bounceState() == vn::ui::BounceState::idle);
    model.prepareWavBounce(false);
    REQUIRE(finish());
    const auto third = s.proc->bouncer.file();
    CHECK(third != second);

    REQUIRE(third.deleteFile());
    model.startWavDrag();
    REQUIRE(finish());
    CHECK(s.proc->bouncer.file().existsAsFile());
    s.proc->setPlayHead(nullptr);
    for (const auto& file : {first, second, s.proc->bouncer.file()})
        file.deleteFile();
}

TEST_CASE("Kymogram PluginEditor constructs and destroys cleanly", "[plugin]") {
    GuiSession s;
    std::unique_ptr<juce::AudioProcessorEditor> ed(s.proc->createEditor());
    REQUIRE(ed != nullptr);
    REQUIRE(ed->getWidth() > 400);
    REQUIRE(ed->getHeight() > 300);
}

TEST_CASE("Kymogram handles prime/odd block sizes, mono bus downmix, bypass, and off-thread state load", "[plugin]") {
    GuiSession s;
    auto& p = *s.proc;
    p.prepareToPlay(48000.0, 512);

    // 1. Prime/odd stereo block sizes with mid-block MIDI events
    double stereoEnergy = 0.0;
    for (int sz : {1, 7, 31, 32, 33, 64, 513, 1024}) {
        juce::AudioBuffer<float> buf(2, sz);
        buf.clear();
        juce::MidiBuffer midi;
        if (sz == 1)
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.85f), 0);
        else if (sz == 31)
            midi.addEvent(juce::MidiMessage::noteOn(1, 67, 0.80f), 13);
        p.processBlock(buf, midi);
        for (int ch = 0; ch < 2; ++ch) {
            for (int i = 0; i < sz; ++i) {
                const float v = buf.getSample(ch, i);
                REQUIRE(std::isfinite(v));
                stereoEnergy += static_cast<double>(v) * v;
            }
        }
    }
    REQUIRE(stereoEnergy > 0.05);

    // 2. processBlockBypassed clears/passes safely without crashing
    {
        juce::AudioBuffer<float> bypassBuf(2, 64);
        bypassBuf.clear();
        juce::MidiBuffer midi;
        p.processBlockBypassed(bypassBuf, midi);
        for (int i = 0; i < 64; ++i)
            REQUIRE(std::isfinite(bypassBuf.getSample(0, i)));
    }

    // 3. Mono output bus (including block larger than monoScratchR_ = 2048 to exercise chunking)
    {
        juce::AudioBuffer<float> monoBuf(1, 3072);
        monoBuf.clear();
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 64, 0.90f), 0);
        p.processBlock(monoBuf, midi);
        double monoEnergy = 0.0;
        for (int i = 0; i < 3072; ++i) {
            const float v = monoBuf.getSample(0, i);
            REQUIRE(std::isfinite(v));
            monoEnergy += static_cast<double>(v) * v;
        }
        REQUIRE(monoEnergy > 0.05);
    }

    // 4. Off-thread state load with changed quality (1x -> 4x) and renderQuality must defer latency sync safely
    auto src = std::make_unique<vn::PluginProcessor>();
    src->prepareToPlay(48000.0, 512);
    hba::host::setParameter(*src, "quality", 2.0f); // 4x oversampling
    src->renderQuality.set(2);
    juce::MemoryBlock bytes;
    src->getStateInformation(bytes);
    REQUIRE(bytes.getSize() > 64u);

    hba::host::setParameter(p, "quality", 0.0f); // 1x oversampling (latency = 0)
    p.renderQuality.set(hba::core::kRenderAsLive);
    REQUIRE(p.getLatencySamples() == 0);

    std::thread worker([&] { p.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize())); });
    worker.join();
    // Latency stays deferred off the worker thread and changes on the message thread.
    REQUIRE(p.getLatencySamples() == 0);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return p.getLatencySamples() != 0; }));
    REQUIRE(p.renderQuality.step() == 2);
    REQUIRE(p.getLatencySamples() == vn::Engine::latencyForOversampling(4));
}

TEST_CASE("Kymogram's library files every factory category in the order the bank numbers it", "[plugin][programs]") {
    GuiSession s;
    auto& p = *s.proc;
    const auto firstSeen = [](const std::vector<std::string>& categories) {
        std::vector<std::string> order;
        for (const auto& c : categories)
            if (order.empty() || order.back() != c)
                order.push_back(c);
        return order;
    };
    std::vector<std::string> library, bank;
    const auto& all = p.presets.all();
    for (int i = 0; i < p.getNumPrograms() && i < std::ssize(all); ++i)
        library.push_back(all[static_cast<std::size_t>(i)].category);
    for (int i = 0; i < p.getNumPrograms(); ++i) {
        for (const auto& preset : all)
            if (preset.name == p.getProgramName(i).toStdString()) {
                bank.push_back(preset.category);
                break;
            }
    }
    REQUIRE(bank.size() == static_cast<std::size_t>(p.getNumPrograms()));
    // Each category once and together: a category the library does not know would sort apart from its own.
    CHECK(firstSeen(library) == firstSeen(bank));
    CHECK(firstSeen(library).size() == 12);
}

TEST_CASE("Each engine preset has an engine macro and a separate wheel gesture", "[plugin][programs]") {
    GuiSession s;
    auto& p = *s.proc;
    using P = vn::ParamId;
    constexpr std::array bits{hba::core::kGranularBit, hba::core::kAdditiveBit, hba::core::kSpectralBit};
    std::array<int, bits.size()> counts{};
    const auto& all = p.presets.all();
    for (int i = 0; i < p.getNumPrograms(); ++i) {
        const auto& preset = all.at(static_cast<std::size_t>(i));
        for (std::size_t k = 0; k < bits.size(); ++k) {
            if (preset.category != vn::choices::engine[k + 1])
                continue;
            CAPTURE(preset.name);
            ++counts[k];
            CHECK(preset.params.choice(P::engine) == static_cast<int>(k + 1));
            const auto mode = static_cast<vn::PlayMode>(preset.params.choice(P::playMode));
            CHECK((mode == vn::PlayMode::chromatic || mode == vn::PlayMode::slice));
            CHECK(preset.params.choice(P::source) != vn::kUserSource);
            bool first = false;
            bool wheel = false;
            for (const auto& route : preset.routes) {
                if (!route.active())
                    continue;
                if (route.source == vn::ModSource::wheel) {
                    wheel = true;
                    CHECK(std::none_of(preset.routes.begin(), preset.routes.end(), [&](const auto& other) {
                        return other.active() && other.source == vn::ModSource::macro1 && other.dest == route.dest;
                    }));
                }
                const auto param = vn::Matrix::destInfo(route.dest).param;
                if (param < P::sampleFirst)
                    continue;
                const auto field =
                    static_cast<hba::core::SampleField>(static_cast<int>(param) - static_cast<int>(P::sampleFirst));
                CHECK((hba::core::sampleRange(field).engines & bits[k]) != 0);
                first |= route.source == vn::ModSource::macro1;
            }
            CHECK(first);
            CHECK(wheel);
        }
    }
    for (const int count : counts)
        CHECK(count >= 8);
}

TEST_CASE("Kymogram HostPrograms, Undo/Redo, A/B, and state-load reset/defaults work end to end",
          "[plugin][programs]") {
    GuiSession s;
    auto& p = *s.proc;
    REQUIRE(p.getNumPrograms() == static_cast<int>(hba::product::programs.size()));
    REQUIRE(p.getNumPrograms() >= 50);
    CHECK(p.getProgramName(-1).isEmpty());
    CHECK(p.getProgramName(p.getNumPrograms()).isEmpty());

    // The host's program 5 is programs.txt's sixth name, wherever the library files it.
    const auto& all = p.presets.all();
    const auto at = std::find_if(all.begin(), all.end(),
                                 [&](const vn::Preset& q) { return q.name == p.getProgramName(5).toStdString(); });
    REQUIRE(at != all.end());
    const vn::Preset p5 = *at;
    p.setCurrentProgram(5);
    CHECK(p.getCurrentProgram() == 5);
    CHECK(p.presets.currentName() == p5.name);
    CHECK(p.currentParams()[vn::ParamId::zFreq] == Catch::Approx(p5.params[vn::ParamId::zFreq]).margin(1e-3f));

    // Undo/Redo and A/B history
    vn::PluginModel m(p);
    const float before = m.get(vn::ParamId::zFreq);
    m.begin(vn::ParamId::zFreq);
    m.set(vn::ParamId::zFreq, 0.31f);
    m.end(vn::ParamId::zFreq);
    REQUIRE(m.canUndo());
    CHECK(m.get(vn::ParamId::zFreq) == Catch::Approx(0.31f).margin(0.01f));
    m.undo();
    CHECK(m.get(vn::ParamId::zFreq) == Catch::Approx(before).margin(0.01f));
    REQUIRE(m.canRedo());
    m.redo();
    CHECK(m.get(vn::ParamId::zFreq) == Catch::Approx(0.31f).margin(0.01f));

    m.toggleAB();
    CHECK(m.isSlotB());
    m.begin(vn::ParamId::zFreq);
    m.set(vn::ParamId::zFreq, 0.82f);
    m.end(vn::ParamId::zFreq);
    m.toggleAB();
    CHECK_FALSE(m.isSlotB());
    CHECK(m.get(vn::ParamId::zFreq) == Catch::Approx(0.31f).margin(0.01f));

    // Every modulation destination appears in destGroupOrder() and no group is empty
    const auto groups = m.destGroupOrder();
    const auto dests = m.destinations();
    for (int d : dests) {
        const auto g = std::string(m.destGroup(d));
        CHECK(std::find(groups.begin(), groups.end(), g) != groups.end());
    }
    for (const auto& g : groups) {
        bool hasAny = false;
        for (int d : dests)
            if (m.destGroup(d) == g)
                hasAny = true;
        INFO("group=" << g);
        CHECK(hasAny);
    }

    // setStateInformation resets Undo/Redo & A/B and fills missing parameters with defaults
    juce::ValueTree partial("Kymogram");
    juce::ValueTree onlyOne("PARAM");
    onlyOne.setProperty("id", "zMorph", nullptr);
    onlyOne.setProperty("value", 0.77f, nullptr);
    partial.appendChild(onlyOne, nullptr);
    juce::MemoryBlock bytes;
    if (const auto xml = partial.createXml())
        juce::AudioProcessor::copyXmlToBinary(*xml, bytes);
    p.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));

    CHECK_FALSE(m.canUndo());
    CHECK_FALSE(m.canRedo());
    CHECK_FALSE(m.isSlotB());
    CHECK(p.currentParams()[vn::ParamId::zMorph] == Catch::Approx(0.77f).margin(0.01f));
    CHECK(p.currentParams()[vn::ParamId::zFreq] == Catch::Approx(vn::spec(vn::ParamId::zFreq).def).margin(0.01f));
}

TEST_CASE("Kymogram loads a dropped sample, moves the source to it in one undo step, and recalls it with the session",
          "[plugin][sample]") {
    GuiSession s;
    auto& p = *s.proc;
    const auto loop = writeTestLoop("kymogram-test-loop.wav");

    std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
    auto* editor = dynamic_cast<vn::PluginEditor*>(ed.get());
    REQUIRE(editor != nullptr);
    CHECK(editor->isInterestedInFileDrag({loop.getFullPathName()}));
    CHECK_FALSE(editor->isInterestedInFileDrag({"/tmp/notes.txt"}));
    CHECK_FALSE(editor->isInterestedInFileDrag({"relative.wav"}));

    auto* model = dynamic_cast<vn::PluginModel*>(editor->kitModel());
    REQUIRE(model);
    auto& m = *model;
    const juce::StringArray items{"relative.wav", "/tmp/notes.txt", loop.getFullPathName(),
                                  loop.getSiblingFile("other.WAV").getFullPathName()};
    editor->fileDragEnter(items, 10, 10);
    CHECK(m.sampleDropName() == "kymogram-test-loop.wav");
    editor->fileDragExit(items);
    CHECK(m.sampleDropName().empty());
    CHECK(p.samples.loads() == 0);
    REQUIRE(m.userSample() == nullptr);
    editor->fileDragEnter(items, 10, 10);
    editor->filesDropped(items, 10, 10);
    CHECK(m.sampleDropName().empty());
    REQUIRE(waitForLoads(p.samples, 1));
    m.refreshVisuals();
    const vn::SampleData* live = m.userSample();
    REQUIRE(live != nullptr);
    CHECK(live->user);
    CHECK(live->rate == 44100.0);
    CHECK(live->sliceCount >= 2);
    CHECK(std::abs(live->rootHz - 220.0) < 3.0);
    const auto view = vn::sampleView(*live);
    REQUIRE(view.channels == 2);
    REQUIRE(view.levels == vn::kSampleMips - 1);
    REQUIRE(live->partials);
    REQUIRE(hba::dsp::matches({live->partials.get(), view}));
    CHECK(view.channel[1][0] == Catch::Approx(0.9f * view.channel[0][0]).margin(1e-5f));
    for (int i = 0; i < view.levels; ++i) {
        const auto& side = view.level[static_cast<std::size_t>(i)];
        CHECK(side[1][0] == Catch::Approx(0.9f * side[0][0]).margin(1e-5f));
    }
    CHECK(m.sampleNote().find("kymogram-test-loop") != std::string::npos);
    CHECK(std::lround(m.get(vn::ParamId::source)) == vn::kUserSource);
    REQUIRE(m.canUndo());
    m.undo();
    CHECK(std::lround(m.get(vn::ParamId::source)) != vn::kUserSource);
    m.redo();
    CHECK(std::lround(m.get(vn::ParamId::source)) == vn::kUserSource);

    // Mutate's level limit measures the player's own sample, in Slice mode too, rather than silence.
    auto measured = p.currentParams();
    CHECK(m.noteLevel(measured).rmsDb > -50.0f);
    measured[vn::ParamId::playMode] = static_cast<float>(vn::PlayMode::slice);
    CHECK(m.noteLevel(measured).rmsDb > -50.0f);

    // It sounds.
    double energy = 0.0;
    for (int b = 0; b < 40; ++b) {
        juce::AudioBuffer<float> buf(2, 256);
        buf.clear();
        juce::MidiBuffer midi;
        if (b == 0)
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.9f), 0);
        p.processBlock(buf, midi);
        for (int i = 0; i < 256; ++i)
            energy += static_cast<double>(buf.getSample(0, i)) * buf.getSample(0, i);
    }
    CHECK(energy > 0.05);

    // A new session holds the same sample, built from the same audio.
    juce::MemoryBlock bytes;
    p.getStateInformation(bytes);
    auto p2 = std::make_unique<vn::PluginProcessor>();
    p2->prepareToPlay(48000.0, 256);
    p2->setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    const auto recalled = p2->samples.current();
    REQUIRE(recalled != nullptr);
    CHECK(recalled->length == live->length);
    CHECK(recalled->rate == live->rate);
    CHECK(recalled->rootHz == live->rootHz);
    CHECK(recalled->sliceCount == live->sliceCount);
    CHECK(recalled->mips[0] == live->mips[0]);
    CHECK(recalled->stereo == live->stereo);
    REQUIRE(recalled->partials);
    CHECK(*recalled->partials == *live->partials);
    CHECK(p2->samples.loads() == 0); // recalled, not loaded: the editor leaves the source alone
    CHECK(std::lround(p2->currentParams()[vn::ParamId::source]) == vn::kUserSource);
    // The sample is no parameter: the parameters' state holds no trace of it.
    CHECK_FALSE(p2->state.state.getChildWithName("UserSample").isValid());

    // A session saved without one leaves Kymogram with none.
    auto p3 = std::make_unique<vn::PluginProcessor>();
    juce::MemoryBlock empty;
    p3->getStateInformation(empty);
    p2->setStateInformation(empty.getData(), static_cast<int>(empty.getSize()));
    CHECK(p2->samples.current() == nullptr);

    // A file Kymogram does not read is refused at once; a corrupt one fails and says so, leaving the sample alone.
    CHECK_FALSE(m.loadSampleFile("/tmp/notes.txt"));
    const auto bogus = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("kymogram-bogus.wav");
    bogus.replaceWithText("not audio");
    REQUIRE(m.loadSampleFile(bogus.getFullPathName().toStdString()));
    for (int tries = 0; tries < 200 && m.sampleNote().find("not an audio file") == std::string::npos; ++tries)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(m.sampleNote().find("not an audio file") != std::string::npos);
    CHECK(p.samples.current() != nullptr);
    bogus.deleteFile();

    // The drag-out bounce renders the player's sample through its slices.
    vn::BounceRequest req;
    req.params = p.currentParams();
    req.params[vn::ParamId::playMode] = static_cast<float>(vn::PlayMode::slice);
    req.routes = p.modulation.routes();
    req.curves = p.curves.all();
    req.sampleRate = 48000.0;
    req.bpm = 128.0;
    req.oversampling = 1;
    req.userSample = p.samples.current();
    REQUIRE(p.bouncer.start(req, "Slices"));
    for (int tries = 0; tries < 400 && p.bouncer.state() == vn::ui::BounceState::rendering; ++tries)
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    REQUIRE(p.bouncer.state() == vn::ui::BounceState::ready);
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(p.bouncer.file()));
    REQUIRE(reader != nullptr);
    juce::AudioBuffer<float> out(2, static_cast<int>(reader->lengthInSamples));
    REQUIRE(reader->read(&out, 0, out.getNumSamples(), 0, true, true));
    CHECK(out.getMagnitude(0, 0, out.getNumSamples()) > 0.05f);
    p.bouncer.file().deleteFile();
    loop.deleteFile();
}

TEST_CASE("A sample loaded as the editor closes is the source when it opens again, once", "[plugin][sample]") {
    GuiSession s;
    auto& p = *s.proc;
    juce::MemoryBlock saved;
    p.getStateInformation(saved);
    std::vector<float> tone(12000);
    for (std::size_t i = 0; i < tone.size(); ++i)
        tone[i] = static_cast<float>(0.5 * std::sin(2.0 * std::numbers::pi * 220.0 * static_cast<double>(i) / 48000.0));
    const juce::TemporaryFile wav(".wav");
    const auto path = wav.getFile().getFullPathName().toStdString();
    REQUIRE(hba::core::writeWavFloat(path, tone, 1, 48000));
    const auto source = [&p] { return static_cast<int>(std::lround(p.currentParams()[vn::ParamId::source])); };
    const int before = source();
    REQUIRE(before != vn::kUserSource);
    const auto loadAndClose = [&] {
        const auto loads = p.samples.loads();
        REQUIRE(vn::PluginModel(p).loadSampleFile(path));
        REQUIRE(hba::host::runMessageThreadUntil([&] { return p.samples.loads() == loads + 1; }, 30.0));
        CHECK(source() == before);
    };
    loadAndClose();
    {
        vn::PluginModel reopened(p);
        reopened.refreshVisuals();
        CHECK(source() == vn::kUserSource);
        reopened.undo();
        CHECK(source() == before);
        reopened.refreshVisuals();
        CHECK(source() == before);
    }
    {
        vn::PluginModel again(p);
        again.refreshVisuals();
        CHECK(source() == before);
    }
    SECTION("A host program selected while closed wins even if the load finishes later") {
        const auto loads = p.samples.loads();
        REQUIRE(vn::PluginModel(p).loadSampleFile(path));
        const bool waitForCompletion = GENERATE(false, true);
        if (waitForCompletion)
            REQUIRE(waitForLoads(p.samples, loads + 1));
        p.setCurrentProgram(5);
        REQUIRE(p.getCurrentProgram() == 5);
        const auto chosen = source();
        REQUIRE(chosen != vn::kUserSource);
        REQUIRE(waitForLoads(p.samples, loads + 1));
        vn::PluginModel reopened(p);
        reopened.refreshVisuals();
        CHECK(source() == chosen);
        CHECK(p.samples.current() != nullptr);
    }
    SECTION("A session opened after the load keeps its source") {
        loadAndClose();
        p.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        vn::PluginModel recalled(p);
        recalled.refreshVisuals();
        CHECK(source() == before);
    }
}

TEST_CASE("Kymogram replays the saved Additive analysis and rebuilds a damaged one from the embedded audio",
          "[plugin][sample]") {
    GuiSession s;
    auto& store = s.proc->samples;
    const auto loop = writeTestLoop("kymogram-analysis-" + juce::Uuid().toString() + ".wav");
    REQUIRE(store.load(loop));
    REQUIRE(waitForLoads(store, 1));
    loop.deleteFile();
    const auto live = store.current();
    REQUIRE(live);
    REQUIRE(live->partials);
    juce::ValueTree session("Kymogram");
    store.appendState(session);
    auto audio = session.getChildWithName("UserSample");
    const auto* flac = audio["flac"].getBinaryData();
    const auto* cache = audio["partials"].getBinaryData();
    REQUIRE(flac);
    REQUIRE(cache);
    const auto decoded = vn::partial_state::restore(*cache, *flac, live->rate, live->length, 2);
    REQUIRE(decoded);
    CHECK(*decoded == *live->partials);
    CHECK_FALSE(vn::partial_state::restore(*cache, *flac, live->rate, live->length, 1));
    auto other = *flac;
    other[0] ^= 1;
    CHECK_FALSE(vn::partial_state::restore(*cache, other, live->rate, live->length, 2));

    // A deliberately different analysis distinguishes true recall from analysing the file again.
    auto marked = *decoded;
    marked.referenceHz += 10.f;
    const auto recall = [&](const juce::MemoryBlock& model) {
        auto copy = session.createCopy();
        copy.getChildWithName("UserSample").setProperty("partials", model, nullptr);
        juce::MemoryBlock bytes;
        juce::AudioProcessor::copyXmlToBinary(*copy.createXml(), bytes);
        s.proc->setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
        const auto sample = store.current();
        REQUIRE(sample);
        REQUIRE(sample->partials);
        return sample->partials;
    };
    CHECK(*recall(vn::partial_state::save(marked, *flac)) == marked);
    REQUIRE_FALSE(marked.track.empty());
    marked.track[0] = static_cast<std::int32_t>(marked.steadyHz.size());
    CHECK(*recall(vn::partial_state::save(marked, *flac)) == *live->partials);
    CHECK(*recall(juce::MemoryBlock(cache->getData(), cache->getSize() / 2)) == *live->partials);
}

TEST_CASE("Kymogram keeps opposite-polarity stereo and a playable Classic source", "[plugin][sample]") {
    GuiSession s;
    auto& store = s.proc->samples;
    const juce::TemporaryFile file(".wav");
    std::vector<float> audio(48000);
    for (std::size_t i = 0; i < audio.size(); i += 2) {
        audio[i] = static_cast<float>(std::sin(std::numbers::pi * 330.0 * static_cast<double>(i) / 48000.0));
        audio[i + 1] = -audio[i];
    }
    REQUIRE(hba::core::writeWavFloat(file.getFile().getFullPathName().toStdString(), audio, 2, 48000));
    REQUIRE(store.load(file.getFile()));
    REQUIRE(waitForLoads(store, 1));
    const auto sample = store.current();
    REQUIRE(sample);
    REQUIRE(sample->partials);
    const auto view = vn::sampleView(*sample);
    REQUIRE(view.channels == 2);
    CHECK(sample->rootHz == Catch::Approx(330.0).margin(1.0));
    CHECK(std::abs(sample->mips[0][36]) > 0.5f);
    CHECK(std::abs(view.channel[0][36]) > 0.5f);
    CHECK(std::abs(view.channel[0][36] + view.channel[1][36]) < 1e-5f);
}

TEST_CASE("Kymogram reads a damaged float file with its bad samples silent, and refuses a silent file and a rate it "
          "cannot play, saying why",
          "[plugin][sample]") {
    GuiSession s;
    auto& p = *s.proc;
    vn::PluginModel m(p);
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("kymogram-sample-" + juce::Uuid().toString());
    REQUIRE(dir.createDirectory());
    const auto write = [&dir](const char* name, const std::vector<float>& mono, int rate) {
        const auto file = dir.getChildFile(name);
        REQUIRE(hba::core::writeWavFloat(file.getFullPathName().toStdString(), mono, 1, rate));
        return file;
    };
    const auto noteSays = [&m](const char* words) {
        for (int tries = 0; tries < 200 && m.sampleNote().find(words) == std::string::npos; ++tries)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        return m.sampleNote().find(words) != std::string::npos;
    };

    // A second of 220 Hz with an infinite sample and a NaN in it.
    std::vector<float> tone(48000);
    for (std::size_t i = 0; i < tone.size(); ++i)
        tone[i] = static_cast<float>(0.5 * std::sin(2.0 * std::numbers::pi * 220.0 * static_cast<double>(i) / 48000.0));
    tone[1001] = std::numeric_limits<float>::infinity();
    tone[2002] = std::numeric_limits<float>::quiet_NaN();
    REQUIRE(m.loadSampleFile(write("Damaged Tone.wav", tone, 48000).getFullPathName().toStdString()));
    REQUIRE(waitForLoads(p.samples, 1));
    const auto loaded = p.samples.current();
    REQUIRE(loaded != nullptr);
    CHECK(loaded->name == "Damaged Tone");
    CHECK(loaded->rate == 48000.0);
    REQUIRE(!loaded->mips[0].empty());
    CHECK(std::ranges::all_of(loaded->mips[0], [](float v) { return std::isfinite(v); }));
    CHECK(std::abs(loaded->rootHz - 220.0) < 3.0);
    CHECK(vn::sampleView(*loaded).channels == 1);
    REQUIRE(loaded->partials);

    juce::ValueTree legacy("Kymogram");
    p.samples.appendState(legacy);
    auto child = legacy.getChildWithName("UserSample");
    child.setProperty("version", 1, nullptr);
    child.removeProperty("partials", nullptr);
    auto reopened = std::make_unique<vn::PluginProcessor>();
    reopened->samples.restoreState(legacy);
    const auto restored = reopened->samples.current();
    REQUIRE(restored);
    CHECK(restored->mips == loaded->mips);
    REQUIRE(restored->partials);
    CHECK(*restored->partials == *loaded->partials);

    REQUIRE(
        m.loadSampleFile(write("Silence.wav", std::vector<float>(4096, 0.0f), 48000).getFullPathName().toStdString()));
    CHECK(noteSays("Silence.wav is silent"));
    REQUIRE(m.loadSampleFile(write("Too Fast.wav", tone, 768000).getFullPathName().toStdString()));
    CHECK(noteSays("above 384 kHz"));
    CHECK(p.samples.current() == loaded);
    CHECK(p.samples.loads() == 1);
    dir.deleteRecursively();
}

TEST_CASE("Kymogram says a long file was cut to its first 30 seconds, also when the session is recalled",
          "[plugin][sample]") {
    GuiSession s;
    auto& p = *s.proc;
    vn::PluginModel m(p);
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("kymogram-long-" + juce::Uuid().toString());
    REQUIRE(dir.createDirectory());
    constexpr int rate = 8000;
    const auto load = [&](const char* name, int seconds) {
        std::vector<float> tone(static_cast<std::size_t>(rate * seconds));
        for (std::size_t i = 0; i < tone.size(); ++i)
            tone[i] =
                static_cast<float>(0.5 * std::sin(2.0 * std::numbers::pi * 220.0 * static_cast<double>(i) / rate));
        const auto file = dir.getChildFile(name);
        REQUIRE(hba::core::writeWavFloat(file.getFullPathName().toStdString(), tone, 1, rate));
        const auto before = p.samples.loads();
        REQUIRE(m.loadSampleFile(file.getFullPathName().toStdString()));
        for (int tries = 0; tries < 3000 && p.samples.loads() == before; ++tries)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        REQUIRE(p.samples.loads() == before + 1);
    };

    load("Short.wav", 2);
    CHECK(m.sampleNote().find("2.00 s") != std::string::npos);
    CHECK(m.sampleNote().find("First") == std::string::npos);

    load("Long.wav", 31);
    REQUIRE(p.samples.current() != nullptr);
    CHECK(p.samples.current()->length == 30 * rate);
    CHECK(m.sampleNote().find("First 30.00 s") != std::string::npos);

    juce::MemoryBlock session;
    p.getStateInformation(session);
    auto reopened = std::make_unique<vn::PluginProcessor>();
    reopened->setStateInformation(session.getData(), static_cast<int>(session.getSize()));
    CHECK(reopened->samples.note() == m.sampleNote());
    dir.deleteRecursively();
}

TEST_CASE("Kymogram microtuning follows A4 pitch, Scala .scl/.kbm, live MTS-ESP, MTS SysEx, and session recall",
          "[plugin][tuning]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    hba::host::test::probeMicrotuning<vn::PluginProcessor>([](vn::PluginProcessor& proc) {
        auto set = [&](const char* key, float real) {
            auto* p = dynamic_cast<juce::RangedAudioParameter*>(proc.state.getParameter(key));
            REQUIRE(p != nullptr);
            p->setValueNotifyingHost(p->convertTo0to1(real));
        };
        proc.modulation.setRoutes({});
        set("source", 10.0f); // Sub Fold scan table: pure fundamental at start = 0
        set("playMode", static_cast<float>(vn::PlayMode::wavescan));
        set("start", 0.0f);
        set("tune", 0.0f);
        set("fine", 0.0f);
        set("dacClock", 48000.0f);
        set("interp", static_cast<float>(vn::Interp::sinc));
        set("bits", 24.0f);
        set("muLaw", 0.0f);
        set("recon", static_cast<float>(vn::Recon::raw));
        set("preamp", 0.0f);
        set("subLevel", 0.0f);
        set("zModel", 14.0f); // Warm Tape LP wide open
        set("zMorph", 0.0f);
        set("zFreq", 1.0f);
        set("zDrive", 0.0f);
        set("zEnvAmt", 0.0f);
        set("busDrive", 0.0f);
        set("chorusMix", 0.0f);
        set("delayMix", 0.0f);
        set("roomMix", 0.0f);
        set("spread", 0.0f);
        set("drift", 0.0f);
        set("ampAttack", 1.0f);
        set("ampSustain", 1.0f);
        set("ampRelease", 15.0f);
        set("glideMs", 0.0f);
        set("octave", 0.0f);
        set("outputGain", 0.0f);
    });
}

TEST_CASE("An older session opened over a live sound resets every absent engine control", "[plugin][engine]") {
    GuiSession session;
    auto& p = *session.proc;
    auto old = p.state.copyState();
    for (const auto& row : vn::kParams) {
        if (row.section != vn::Section::engine)
            continue;
        const auto key = hba::host::toJuce(row.key);
        old.removeChild(old.getChildWithProperty("id", key), nullptr);
        auto* param = p.state.getParameter(key);
        REQUIRE(param);
        param->setValueNotifyingHost(row.def == row.max ? 0.0f : 1.0f);
    }
    REQUIRE(p.currentParams().choice(vn::ParamId::engine) == 3);
    juce::MemoryBlock bytes;
    juce::AudioProcessor::copyXmlToBinary(*old.createXml(), bytes);
    p.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    const auto restored = p.currentParams();
    for (const auto& row : vn::kParams)
        if (row.section == vn::Section::engine) {
            CAPTURE(row.key);
            CHECK(restored[row.id] == Catch::Approx(row.def).margin(0.0001f));
        }
}

TEST_CASE("A DAW macro plays all 21 engine controls through a recalled matrix", "[plugin][engine]") {
    GuiSession s;
    using P = vn::ParamId;
    auto& processor = *s.proc;
    vn::PluginModel model(processor);
    vn::ModRoutes routes{};
    for (const auto field : hba::core::kSampleOrder) {
        const auto id = vn::sampleParam(field);
        model.begin(id);
        model.set(id, vn::spec(id).min);
        model.end(id);
        routes[static_cast<std::size_t>(field)] = vn::Matrix::route(vn::ModSource::macro1, id, 1.0f);
    }
    processor.modulation.setRoutes(routes);
    for (const auto engine : {vn::SampleEngine::granular, vn::SampleEngine::additive, vn::SampleEngine::spectral}) {
        CAPTURE(static_cast<int>(engine));
        model.begin(P::engine);
        model.set(P::engine, static_cast<float>(engine));
        model.end(P::engine);
        juce::MemoryBlock session;
        processor.getStateInformation(session);
        auto fresh = std::make_unique<vn::PluginProcessor>();
        fresh->setStateInformation(session.getData(), static_cast<int>(session.getSize()));
        fresh->prepareToPlay(8000.0, 128);
        auto* macro = fresh->state.getParameter("macro1");
        REQUIRE(macro);
        REQUIRE(macro->isAutomatable());
        juce::AudioBuffer<float> audio(2, 128);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), 8);
        fresh->processBlock(audio, midi);
        const auto before = fresh->engine().telemetry().modulated;
        macro->setValueNotifyingHost(1.0f);
        for (int i = 0; i < 4; ++i)
            fresh->processBlock(audio, midi);
        const auto& t = fresh->engine().telemetry();
        CHECK(t.sampleRate == 8000.0f);
        REQUIRE(t.leadEngine == engine);
        for (const auto field : hba::core::kSampleOrder) {
            const auto id = vn::sampleParam(field);
            CAPTURE(vn::spec(id).key);
            CHECK(before[id] == Catch::Approx(vn::spec(id).min));
            CHECK(t.modulated[id] > before[id]);
        }
    }
}

TEST_CASE("MPE sustain and panic belong to the sending member", "[plugin][mpe]") {
    hba::host::test::probeMemberIsolation<vn::PluginProcessor>();
}

TEST_CASE("A sustain pedal held into a re-prepare is up after it", "[plugin][pedal]") {
    GuiSession s;
    auto& proc = *s.proc;
    const auto play = [&proc](std::initializer_list<juce::MidiMessage> messages) {
        juce::AudioBuffer<float> audio(2, 256);
        juce::MidiBuffer midi;
        for (const auto& message : messages)
            midi.addEvent(message, 0);
        proc.processBlock(audio, midi);
        return proc.telemetry.read().activeVoices;
    };
    play({juce::MidiMessage::controllerEvent(1, 64, 127)});
    proc.prepareToPlay(48000.0, 256);
    REQUIRE(play({juce::MidiMessage::noteOn(1, 60, 0.9f)}) > 0);
    int voices = play({juce::MidiMessage::noteOff(1, 60)});
    for (int block = 0; block < 4000 && voices > 0; ++block)
        voices = play({});
    CHECK(voices == 0);
}

TEST_CASE("Kymogram's meter rests while the host bypasses it", "[plugin][bypass]") {
    GuiSession s;
    auto& proc = *s.proc;
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 48, static_cast<juce::uint8>(110)), 0);
    for (int block = 0; block < 8; ++block)
        proc.processBlock(audio, midi);
    const auto heard = proc.telemetry.read();
    REQUIRE(heard.peakL > 0.01f);
    REQUIRE(heard.peakR > 0.01f);
    proc.processBlockBypassed(audio, midi);
    const auto passed = proc.telemetry.read();
    CHECK(passed.peakL == 0.0f);
    CHECK(passed.peakR == 0.0f);
    CHECK(passed.limiterGrDb == 0.0f);
}

TEST_CASE("The dragged-out WAV plays the mod wheel where the player has it", "[plugin][bounce]") {
    GuiSession s;
    vn::PluginModel model(*s.proc);
    const auto faults =
        hba::host::probeWheelExport(*s.proc, model, static_cast<int>(vn::ModSource::wheel),
                                    {static_cast<int>(vn::ParamId::zFreq), static_cast<int>(vn::ParamId::ampAttack)});
    CHECK(faults == std::vector<std::string>{});
}

TEST_CASE("A held touch chord plays through a host's reset and a new prepare, and ends when it is let go",
          "[plugin][touch]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto proc = std::make_unique<vn::PluginProcessor>();
    vn::PluginModel model(*proc);
    CHECK(hba::host::heldTouchFaults(*proc, [&](bool on) { model.setTouchPlay(on, 60); }) == "");
}
