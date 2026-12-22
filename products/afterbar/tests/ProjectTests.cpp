// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The files a project reads and writes: MIDI files, WAVs and the prints it keeps.

#include "Helpers.h"
#include <hba/core/wav.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>

using namespace afterbar;
using namespace afterbar::test;

TEST_CASE("A DAW can reopen a two-bar 6/8 file including final rest, tempo and channel 10") {
    Clip source{{120, 6, 8}, 2, {{12, 38, 12, 90}, {288, 42, 24, 81}, {312, 42, 13, 110}}};
    source.drums = true;
    auto bytes = midiFile(source);
    juce::MemoryInputStream stream(bytes.data(), bytes.size(), false);
    juce::MidiFile file;
    REQUIRE(file.readFrom(stream));
    CHECK(file.getTimeFormat() == 960);
    CHECK(file.getLastTimestamp() == 5760);
    juce::MidiMessageSequence meter, tempo;
    file.findAllTimeSigEvents(meter);
    file.findAllTempoEvents(tempo);
    REQUIRE(meter.getNumEvents() == 1);
    REQUIRE(tempo.getNumEvents() == 1);
    int num = 0, den = 0;
    meter.getEventPointer(0)->message.getTimeSignatureInfo(num, den);
    CHECK(num == 6);
    CHECK(den == 8);
    CHECK(tempo.getEventPointer(0)->message.getTempoSecondsPerQuarterNote() == 0.5);
    auto restored = readMidi(bytes, Grid{174, 4, 4});
    CHECK(restored.grid == source.grid);
    CHECK(restored.notes == source.notes);
    CHECK(restored.drums);
    CHECK(restored.bars == 2);
}

TEST_CASE("Selecting a WAV loads whole bars only, and a rejected import leaves A intact") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto* first = test::byId(*editor, "First phrase");
    REQUIRE(first);
    dynamic_cast<juce::Button*>(test::byId(*first, "Skip to editor"))->onClick();
    auto* drop = dynamic_cast<juce::FileDragAndDropTarget*>(editor.get());
    REQUIRE(drop);
    juce::TemporaryFile tmp(".wav");
    auto path = tmp.getFile().getFullPathName();
    auto wav = waveUrl({{120, 4, 4}, 1, {}, std::vector<float>(96000, 0.25f), 48000});
    juce::MemoryOutputStream bytes;
    REQUIRE(juce::Base64::convertFromBase64(bytes, wav.substr(wav.find(',') + 1)));
    REQUIRE(tmp.getFile().replaceWithData(bytes.getData(), bytes.getDataSize()));
    drop->filesDropped({path}, 0, 0);
    REQUIRE(p.book.get().lane().a);
    auto original = p.book.get().lane().a;
    CHECK(p.book.get().lane().a->bars == 1);
    CHECK(p.book.get().lane().a->audio.size() == 96000);
    dynamic_cast<juce::TextEditor*>(test::byId(*editor, "Tempo"))->setText("174", false);
    drop->filesDropped({path}, 0, 0);
    CHECK(p.book.get().lane().a == original);
}

TEST_CASE("A FLAC or AIFF drop loads whole bars as a WAV does, and an MP3 is refused with the reason") {
    juce::ScopedJuceInitialiser_GUI gui;
    juce::AudioBuffer<float> bar(1, 96000);
    for (int i = 0; i < bar.getNumSamples(); ++i)
        bar.setSample(0, i, .25f * std::sin(static_cast<float>(i) * .01f));
    const auto write = [&](juce::AudioFormat&& format, const juce::File& file) {
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream>(file);
        auto writer = format.createWriterFor(
            out, juce::AudioFormatWriterOptions{}.withSampleRate(48000).withNumChannels(1).withBitsPerSample(24));
        REQUIRE(writer != nullptr);
        REQUIRE(writer->writeFromAudioSampleBuffer(bar, 0, bar.getNumSamples()));
    };
    juce::TemporaryFile flac(".flac"), aiff(".aiff"), mp3(".mp3");
    write(juce::FlacAudioFormat{}, flac.getFile());
    write(juce::AiffAudioFormat{}, aiff.getFile());
    REQUIRE(mp3.getFile().replaceWithText("frames"));
    for (auto* file : {&flac, &aiff, &mp3}) {
        INFO(file->getFile().getFileName());
        Processor p;
        std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
        dynamic_cast<juce::Button*>(test::byId(*test::byId(*editor, "First phrase"), "Skip to editor"))->onClick();
        auto* drop = dynamic_cast<juce::FileDragAndDropTarget*>(editor.get());
        REQUIRE(drop);
        drop->filesDropped({file->getFile().getFullPathName()}, 0, 0);
        INFO(editor->getDescription());
        if (file == &mp3) {
            CHECK_FALSE(p.book.get().lane().a);
            CHECK(editor->getDescription().contains("MP3 starts after beat one"));
            continue;
        }
        REQUIRE(p.book.get().lane().a);
        CHECK(p.book.get().lane().a->bars == 1);
        CHECK(p.book.get().lane().a->audio.size() == 96000);
    }
}

TEST_CASE("Four WAVs enter the grid atomically, and a band file can be dropped back into the editor") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto* drop = dynamic_cast<juce::FileDragAndDropTarget*>(editor.get());
    REQUIRE(drop);
    juce::StringArray paths;
    juce::TemporaryFile files[4]{juce::TemporaryFile(".wav"), juce::TemporaryFile(".wav"), juce::TemporaryFile(".wav"),
                                 juce::TemporaryFile(".wav")};
    for (int i = 0; i < 4; ++i) {
        auto& file = files[i].getFile();
        auto wav = waveUrl({{120, 4, 4}, 1, {}, std::vector<float>(48000, (i + 1) * .1f), 24000});
        juce::MemoryOutputStream bytes;
        REQUIRE(juce::Base64::convertFromBase64(bytes, wav.substr(wav.find(',') + 1)));
        REQUIRE(file.replaceWithData(bytes.getData(), bytes.getDataSize()));
        paths.add(file.getFullPathName());
    }
    drop->filesDropped(paths, 0, 0);
    auto song = p.book.get();
    for (int i = 0; i < 4; ++i) {
        REQUIRE(song.lanes[size_t(i)].a);
        CHECK(std::abs(song.lanes[size_t(i)].a->audio.front() - .1f * float(i + 1)) < .0001f);
    }
    paths.set(2, "missing.wav");
    drop->filesDropped(paths, 0, 0);
    CHECK(p.book.get() == song);
    juce::TemporaryFile mid(".mid");
    auto band = exampleSong();
    auto midi = bandMidi(band);
    REQUIRE(mid.getFile().replaceWithData(midi.data(), midi.size()));
    drop->filesDropped({mid.getFile().getFullPathName()}, 0, 0);
    for (int i = 0; i < 4; ++i)
        CHECK(p.book.get().lanes[size_t(i)].a->notes == band.lanes[size_t(i)].selected()->notes);
    p.book.undo();
    CHECK(p.book.get() == song);
}

TEST_CASE("Files dropped together on the first screen each name their own part when one MIDI file holds two",
          "[welcome][import]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    Window editor(p.createEditor());
    juce::TemporaryFile beat(".mid"), bass(".wav"), keys(".wav");
    juce::MidiMessageSequence track;
    for (int channel : {1, 2}) {
        track.addEvent(juce::MidiMessage::noteOn(channel, 48 + channel, juce::uint8(90)), 0);
        track.addEvent(juce::MidiMessage::noteOff(channel, 48 + channel), 960);
    }
    track.addEvent(juce::MidiMessage::endOfTrack(), 3840);
    track.updateMatchedPairs();
    juce::MidiFile midi;
    midi.setTicksPerQuarterNote(960);
    midi.addTrack(track);
    juce::MemoryOutputStream bytes;
    REQUIRE(midi.writeTo(bytes));
    REQUIRE(beat.getFile().replaceWithData(bytes.getData(), bytes.getDataSize()));
    for (auto* wave : {&bass, &keys}) {
        auto wav = waveUrl({{120, 4, 4}, 1, {}, std::vector<float>(48000, .1f), 24000});
        juce::MemoryOutputStream pcm;
        REQUIRE(juce::Base64::convertFromBase64(pcm, wav.substr(wav.find(',') + 1)));
        REQUIRE(wave->getFile().replaceWithData(pcm.getData(), pcm.getDataSize()));
    }
    juce::StringArray paths;
    for (auto* file : {&beat, &bass, &keys})
        paths.add(file->getFile().getFullPathName());
    dynamic_cast<juce::FileDragAndDropTarget&>(*editor).filesDropped(paths, 0, 0);
    auto named = [](const juce::TemporaryFile& file) {
        return file.getFile().getFileNameWithoutExtension().substring(0, 24).toStdString();
    };
    std::vector<std::string> names;
    const auto song = p.book.get();
    for (int i = 0; i < song.count(); ++i)
        names.push_back(song.lanes[size_t(i)].name);
    CHECK(names == std::vector{named(beat), std::string("Part 2"), named(bass), named(keys)});
    CHECK(song.lanes[1].a->notes.front().pitch == 50);
    CHECK_FALSE(song.lanes[2].a->audio.empty());
}

TEST_CASE("A file on the welcome page ignores grid coordinates and a bad second import cannot replace the phrase",
          "[welcome][import]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s;
    auto& ed = *s.window;
    auto& guide = control<juce::Component>(ed, "First phrase");
    control(guide, "Import file").onClick();
    auto& bpm = control<juce::TextEditor>(guide, "File tempo");
    bpm.setText("150", false);
    picture(ed, "welcome-import");
    auto& drop = dynamic_cast<juce::FileDragAndDropTarget&>(ed);
    juce::TemporaryFile tmp(".wav");
    auto file = tmp.getFile().getFullPathName();
    REQUIRE(hba::core::writeWavFloat(file.toStdString(), std::vector<float>(38400, .36f), 1, 24000));
    drop.filesDropped({file}, 412, 138);
    auto song = s.p.book.get();
    REQUIRE(song.count() == 1);
    CHECK(song.grid.bpm == 150.);
    REQUIRE(song.lane().a);
    CHECK(guide.isVisible());
    drop.filesDropped({"missing.wav"}, 412, 138);
    CHECK(s.p.book.get() == song);
    control(guide, "Start over").onClick();
    REQUIRE(s.p.book.get() == Song{});
    juce::TemporaryFile mid(".mid");
    Clip c{{120, 4, 4}, 1, {{0, 57, 775, 100}, {11, 64, 500, 65}, {45, 69, 300, 94}}};
    auto bytes = midiFile(c, 7);
    REQUIRE(mid.getFile().replaceWithData(bytes.data(), bytes.size()));
    drop.filesDropped({mid.getFile().getFullPathName()}, 866, 145);
    auto chord = s.p.book.get();
    REQUIRE(chord.count() == 1);
    CHECK(chord.lane().channel == 7);
    CHECK(chord.lane().voice == Voice::poly);
    CHECK(chord.lane().a->notes == c.notes);
    CHECK(guide.isVisible());
}

TEST_CASE("A project counts a reused print for every stored copy before it exceeds the file reader limit", "[print]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song song;
    auto& lane = song.lane();
    lane.a = std::make_shared<Clip>(Clip{song.grid, 64, {{0, 60, 320, 111}}});
    lane.setSound(std::make_shared<Clip>(Clip{song.grid, 64, {}, std::vector<float>(128 * 48000, .1f), 48000}),
                  SoundUse::full);
    for (int i = 0; i < 27; ++i)
        lane.add(*lane.a, "Repeat");
    lane.a.reset();
    Session session(song);
    auto& ed = *session.window;
    control(ed, "Use as A").onClick();
    CHECK(ed.getDescription().contains("project size"));
    CHECK(session.p.book.get() == song);
}
