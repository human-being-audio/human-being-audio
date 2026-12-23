// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Helpers.h"
#include "Shots.h"
#include <array>
#include <cmath>
#include <numbers>

using namespace afterbar;

namespace {
// A clip's notes as decaying strings, so a picture of a recording shows one of the notes beside it.
std::vector<float> plucked(const Clip& clip, double seconds, double brightness) {
    std::vector<float> audio(size_t(seconds * 48000));
    const double tick = 60. / clip.grid.bpm / 960;
    for (const auto& note : clip.notes) {
        const auto start = size_t(note.tick * tick * 48000);
        const double hz = 440 * std::exp2((note.pitch - 69) / 12.);
        for (size_t i = start; i < std::min(audio.size(), start + 48000); ++i) {
            const double t = double(i - start) / 48000;
            const double body = std::sin(2 * std::numbers::pi * hz * t);
            const double edge = brightness * std::sin(4 * std::numbers::pi * hz * t) * std::exp(-14 * t);
            audio[i] += float(note.velocity / 127. * .26 * std::exp(-5 * t) * (1 - std::exp(-900 * t)) * (body + edge));
        }
    }
    return audio;
}
} // namespace

TEST_CASE("Screenshots: the first screen and the example in every mode", "[.shots]") {
    test::Shots s("editor");
    s.shot("first phrase");
    s.click("Skip to editor", s.find("First phrase"));
    s.shot("empty project");
    s.click("Load example");
    s.shot("example");
    for (const char* cell : {"1 Take 1", "4 A", "4 Take 1"}) {
        s.click(cell);
        s.shot(cell);
    }
    for (const char* mode : {"Continue", "Bridge", "New part", "Transcribe", "Replace", "Split mix", "Vary"}) {
        s.click(mode);
        s.shot(juce::String("mode ") + mode);
    }
    s.click("Continue");
    dynamic_cast<juce::ComboBox&>(*s.find("Request part")).setSelectedId(2, juce::sendNotificationSync);
    s.shot("continue all parts");
}

TEST_CASE("Screenshots: every sheet", "[.shots]") {
    test::Shots s("sheets");
    s.click("Skip to editor", s.find("First phrase"));
    s.click("Load example");
    auto* sheet = s.find("Panel");
    REQUIRE(sheet);
    auto close = [&](const char* id) { s.click(id, sheet); };
    s.click("OpenAI");
    s.shot("account");
    s.click("Cancel", s.find("Account", sheet));
    s.click("Routing");
    s.shot("routing");
    close("Apply");
    s.click("1 Take 1");
    s.click("1 lane");
    dynamic_cast<VoiceMenu&>(*s.find("Voice")).customKeys();
    s.shot("custom keys");
    close("Cancel");
}

// The eight pictures on the website, in its order (web/lib/media.ts, afterbarShots), at 2980 by 2050.
TEST_CASE("Screenshots: the website's gallery", "[.shots]") {
    test::Shots s("website");
    test::Transport head;
    head.info.setBpm(174.);
    head.info.setTimeSignature(juce::AudioPlayHead::TimeSignature{4, 4});
    head.info.setIsPlaying(false);
    s.processor.setPlayHead(&head);
    auto shot = [&](const char* name) { s.shot(name, 2.5f); };
    auto open = [&](const Song& song) {
        s.processor.book.restore(song);
        s.editor.reset(s.processor.createEditor());
        s.settle();
    };
    shot("start with a phrase");

    const auto example = exampleSong();
    auto* guide = s.find("First phrase");
    const auto& phrase = *example.lanes[3].takes[0].clip;
    const auto left = plucked(phrase, 6, .5);
    const auto right = plucked(phrase, 6, .1);
    dynamic_cast<juce::ComboBox&>(*s.find("Length", guide)).setSelectedId(4, juce::sendNotificationSync);
    s.click("Arm phrase", guide);
    head.info.setIsPlaying(true);
    juce::AudioBuffer<float> audio(2, 256);
    for (int i = 0; i * 256 < 4 * 48000 * .97; ++i) {
        const double ppq = i * 256 / 48000. * 174 / 60;
        head.info.setPpqPosition(ppq);
        head.info.setPpqPositionOfLastBarStart(std::floor(ppq / 4) * 4);
        audio.copyFrom(0, 0, left.data() + i * 256, 256);
        audio.copyFrom(1, 0, right.data() + i * 256, 256);
        juce::MidiBuffer midi;
        s.processor.processBlock(audio, midi);
    }
    shot("live capture");
    head.info.setIsPlaying(false);
    s.click("Arm phrase", guide);

    auto song = example;
    song.focus = 1;
    song.lane().pick = 3;
    open(song);
    s.click("Play");
    std::vector<float> heard(size_t(48000 * 4.6));
    s.processor.preview.mix(heard.data(), nullptr, int(heard.size()), 48000);
    shot("bridge");
    s.click("Play");
    s.processor.preview.mix(nullptr, nullptr, 0, 48000);

    // Three takes of one performance, as Vary writes them: the picker mixes only takes that share their timing.
    song = example;
    song.focus = 1;
    song.mode = Mode::vary;
    auto& bass = song.lane();
    const auto played = *bass.takes[0].clip;
    bass.a = std::make_shared<Clip>(played);
    bass.b.reset();
    bass.takes.clear();
    const std::array<std::pair<const char*, std::array<int, 6>>, 3> takes{
        {{"Close", {0, 0, -5, 2, 0, -2}}, {"Lift", {0, 3, 2, 5, 3, 5}}, {"Twist", {0, -4, 1, -1, 7, 3}}}};
    for (const auto& [title, steps] : takes) {
        auto clip = played;
        for (size_t i = 0; i < clip.notes.size(); ++i)
            clip.notes[i].pitch += steps[i % steps.size()];
        bass.add(clip, title, {}, .0117);
    }
    bass.pick = 2;
    open(song);
    s.click("Pick bars");
    auto* picker = s.find("Bar picker", s.find("Panel"));
    REQUIRE(picker);
    s.click("Slot 2 bar 1", picker);
    s.click("Slot 2 bar 2", picker);
    s.click("Slot 3 bar 3", picker);
    s.click("Slot 4 bar 4", picker);
    shot("pick bars");

    song = example;
    song.focus = 2;
    auto& keys = song.lane();
    keys.pick = 4;
    keys.setSound(std::make_shared<Clip>(Clip{song.grid, 4, {}, plucked(*keys.selected(), 16 * 60 / 174., .4), 48000}),
                  SoundUse::last);
    open(song);
    shot("printed sound");
    s.click("Request contents");
    shot("what the model gets");

    song = example;
    song.focus = 0;
    open(song);
    s.click("1 lane");
    dynamic_cast<VoiceMenu&>(*s.find("Voice"))
        .setSelectedId(voiceItem(Voice::drums, drums::Kit::addictiveDrums), juce::sendNotificationSync);
    s.click("1 lane");
    shot("drum kit");

    song = example;
    song.mode = Mode::continuation;
    song.focus = 3;
    open(song);
    dynamic_cast<juce::ComboBox&>(*s.find("Request part")).setSelectedId(2, juce::sendNotificationSync);
    shot("four parts");
    s.processor.setPlayHead(nullptr);
}
