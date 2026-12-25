// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Studio.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace afterbar {
std::string waveUrl(const Clip& clip, size_t first, std::string* note) {
    if (first >= clip.audio.size() || clip.audio.size() > maxFrames)
        throw std::runtime_error("Audio exceeds the inline limit. Shorten this take.");
    const int channels = clip.right.empty() ? 1 : 2;
    if (channels == 2 && clip.right.size() != clip.audio.size())
        throw std::runtime_error("Mismatched stereo lengths.");
    if (clip.sampleRate > uploadRate) {
        struct Input final : juce::AudioSource {
            const Clip& source;
            size_t pos;
            Input(const Clip& s, size_t offset) : source(s), pos(offset) {}
            void prepareToPlay(int, double) override {}
            void releaseResources() override {}
            void getNextAudioBlock(const juce::AudioSourceChannelInfo& block) override {
                block.clearActiveBufferRegion();
                int n = int(std::min(size_t(block.numSamples), source.audio.size() - pos));
                if (!n)
                    return;
                block.buffer->copyFrom(0, block.startSample, source.audio.data() + pos, n);
                if (!source.right.empty())
                    block.buffer->copyFrom(1, block.startSample, source.right.data() + pos, n);
                pos += n;
            }
        } input(clip, first);
        juce::ResamplingAudioSource converter(&input, false, channels);
        converter.setResamplingRatio(clip.sampleRate / uploadRate);
        constexpr int block = 4096;
        converter.prepareToPlay(block, uploadRate);
        Clip encoded{clip.grid, clip.bars};
        encoded.sampleRate = uploadRate;
        auto count = int(uploadFrames(clip.audio.size() - first, clip.sampleRate));
        encoded.audio.resize(count);
        if (channels == 2)
            encoded.right.resize(count);
        float* data[] = {encoded.audio.data(), encoded.right.data()};
        juce::AudioBuffer<float> buffer(data, channels, count);
        for (int i = 0; i < count; i += block)
            converter.getNextAudioBlock({&buffer, i, std::min(block, count - i)});
        converter.releaseResources();
        return waveUrl(encoded, 0, note);
    }
    float peak = 0;
    for (auto* ch : {&clip.audio, &clip.right}) {
        if (ch->empty())
            continue;
        for (auto x : std::span(*ch).subspan(first)) {
            if (!std::isfinite(x))
                throw std::runtime_error("The recording contains invalid samples.");
            peak = std::max(peak, std::abs(x));
        }
    }
    if (peak <= silenceThreshold)
        throw std::runtime_error("The captured input is silent.");
    juce::MemoryBlock wav;
    std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::MemoryOutputStream>(wav, false);
    const auto options = juce::AudioFormatWriterOptions{}
                             .withNumChannels(channels)
                             .withSampleRate(clip.sampleRate)
                             .withBitsPerSample(16);
    auto writer = juce::WavAudioFormat{}.createWriterFor(out, options);
    const float* samples[]{clip.audio.data() + first, channels == 2 ? clip.right.data() + first : nullptr};
    std::array<std::vector<float>, 2> attenuated;
    if (peak > 1.f) {
        const float gain = 1.f / peak;
        for (int channel = 0; channel < channels; ++channel) {
            auto& data = attenuated[channel];
            data.assign(samples[channel], samples[channel] + (clip.audio.size() - first));
            juce::FloatVectorOperations::multiply(data.data(), gain, int(data.size()));
            samples[channel] = data.data();
        }
        if (note)
            *note += "Upload reduced by " + juce::String(20. * std::log10(double(peak)), 1).toStdString() +
                     " dB. Original unchanged. ";
    }
    if (!writer || !writer->writeFromFloatArrays(samples, channels, static_cast<int>(clip.audio.size() - first)))
        throw std::runtime_error("Cannot encode this take as WAV.");
    writer.reset();
    const std::string prefix = "data:audio/wav;base64,";
    if (prefix.size() + 4 * ((wav.getSize() + 2) / 3) > 50u * 1024 * 1024)
        throw std::runtime_error("The encoded recording exceeds 50 MiB. Shorten it.");
    return prefix + juce::Base64::toBase64(wav.getData(), wav.getSize()).toStdString();
}

using Error = std::runtime_error;
using Message = juce::MidiMessage;

static void addClock(juce::MidiMessageSequence& track, Grid grid) {
    track.addEvent(Message::tempoMetaEvent(static_cast<int>(std::round(60'000'000 / grid.bpm))));
    track.addEvent(Message::timeSignatureMetaEvent(grid.numerator, grid.denominator));
}
static void addPart(juce::MidiMessageSequence& track, const Clip& clip, int channel, const drums::Map& map) {
    if (clip.notes.empty())
        throw Error("Transcribe audio before MIDI export.");
    for (auto b : clip.bends)
        track.addEvent(Message::pitchWheel(channel, b.value), b.tick);
    for (auto n : outputNotes(clip, map)) {
        track.addEvent(Message::noteOn(channel, n.pitch, static_cast<juce::uint8>(n.velocity)), n.tick);
        track.addEvent(Message::noteOff(channel, n.pitch), n.tick + n.length);
    }
    track.addEvent(Message::endOfTrack(), clip.ticks());
}
static Bytes encodeMidi(juce::MidiFile& file, int type) {
    file.setTicksPerQuarterNote(resolution);
    juce::MemoryOutputStream out;
    if (!file.writeTo(out, type))
        throw Error("Could not encode MIDI.");
    auto* first = static_cast<const std::uint8_t*>(out.getData());
    return {first, first + out.getDataSize()};
}

static Bytes singleMidi(const Clip& clip, int channel, int bendRange, const drums::Map& map) {
    juce::MidiMessageSequence track;
    addClock(track, clip.grid);
    Clip part{clip.grid, clip.bars, clip.notes};
    part.bendRange = bendRange ? bendRange : clip.bendRange;
    appendBends(part, clip, 0);
    addPart(track, part, channel ? channel : clip.drums ? 10 : 1, map);
    juce::MidiFile file;
    file.addTrack(track);
    return encodeMidi(file, 0);
}
Bytes midiFile(const Clip& clip, int channel, int range) { return singleMidi(clip, channel, range, {}); }
Bytes laneMidi(const Lane& lane, const Clip& clip) {
    return singleMidi(clip, lane.channel, lane.bendRange, lane.outputMap());
}
Bytes bandMidi(const Song& song, bool full) {
    const auto path = timeline(song, full ? Listen::song : Listen::mix);
    std::array<Clip, maxLanes> tracks;
    for (const auto& part : path) {
        const auto& src = *part.clip;
        auto& dest = tracks[part.lane];
        if (src.notes.empty())
            throw Error("Mute audio or select MIDI before band export.");
        if (dest.bars && dest.grid != src.grid)
            throw Error("Song export needs one tempo and meter.");
        dest.grid = src.grid;
        dest.bars = part.offset / src.grid.ticks() + src.bars;
        if (dest.bars > 128 || dest.notes.size() + src.notes.size() > maxNotes)
            throw Error("Export up to 128 bars and 16384 notes per part.");
        dest.bendRange = song.lanes[part.lane].bendRange;
        appendBends(dest, src, part.offset);
        for (auto n : src.notes) {
            n.tick += part.offset;
            dest.notes.push_back(n);
        }
    }
    juce::MidiFile file;
    juce::MidiMessageSequence tempo;
    std::array<bool, 17> used{};
    Grid grid;
    int length = 0;
    for (int i = 0; i < song.count(); ++i) {
        const auto& l = song.lanes[i];
        auto* c = &tracks[i];
        if (!c->bars)
            continue;
        if (used.at(l.channel))
            throw Error("Give each audible part a different MIDI channel.");
        used[l.channel] = true;
        if (!length)
            grid = c->grid;
        if (grid != c->grid)
            throw Error("Band export needs one tempo and meter.");
        length = std::max(length, c->ticks());
    }
    if (!length)
        throw Error("Select at least one audible MIDI take.");
    addClock(tempo, grid);
    tempo.addEvent(Message::endOfTrack(), length);
    file.addTrack(tempo);
    for (int i = 0; i < song.count(); ++i) {
        const auto& l = song.lanes[i];
        auto* c = &tracks[i];
        if (!c->bars)
            continue;
        juce::MidiMessageSequence track;
        track.addEvent(Message::textMetaEvent(3, juce::String::fromUTF8(l.name.c_str())));
        addPart(track, *c, l.channel, l.outputMap());
        file.addTrack(track);
    }
    return encodeMidi(file, 1);
}

std::vector<TrackFile> splitMidi(std::span<const std::uint8_t> bytes, Grid grid) {
    juce::MemoryInputStream input(bytes.data(), bytes.size(), false);
    juce::MidiFile file;
    if (!file.readFrom(input) || file.getTimeFormat() <= 0)
        throw Error("Use a MIDI file with musical time.");
    juce::MidiMessageSequence meter, tempo;
    file.findAllTimeSigEvents(meter);
    file.findAllTempoEvents(tempo);
    if (meter.getNumEvents() > 1 || tempo.getNumEvents() > 1 || meter.getEndTime() > 0 || tempo.getEndTime() > 0)
        throw Error("Use a single tempo and time signature at the start.");
    if (meter.getNumEvents())
        meter.getEventPointer(0)->message.getTimeSignatureInfo(grid.numerator, grid.denominator);
    if (tempo.getNumEvents())
        grid.bpm = std::round(60'000. / tempo.getEventPointer(0)->message.getTempoSecondsPerQuarterNote()) / 1000.;
    if (!grid.valid())
        throw Error("Unsupported MIDI tempo or meter.");
    const double scale = resolution / double(file.getTimeFormat());
    bool generalMidi = false;
    for (int i = 0; i < file.getNumTracks(); ++i)
        for (auto* e : *file.getTrack(i))
            if (const auto& m = e->message; m.isSysEx() && m.getSysExDataSize() == 4) {
                // Universal non-real-time, any device: General MIDI 1 or 2 System On.
                const auto* d = m.getSysExData();
                generalMidi |= d[0] == 0x7e && d[2] == 0x09 && (d[3] == 0x01 || d[3] == 0x03);
            }
    std::vector<TrackFile> result;
    for (int i = 0; i < file.getNumTracks(); ++i) {
        auto* track = file.getTrack(i);
        std::string name;
        const auto ticks = track->getEndTime() * scale;
        if (ticks > 128 * grid.ticks())
            throw Error("Use up to 128 bars.");
        std::array<std::vector<Note>, 16> groups;
        std::array<std::vector<Bend>, 16> bends;
        for (auto* e : *track) {
            const auto& m = e->message;
            if (m.isTrackNameEvent())
                name = m.getTextFromTextMetaEvent().substring(0, 24).toStdString();
            if (m.isPitchWheel()) {
                auto& curve = bends.at(m.getChannel() - 1);
                if (curve.size() >= maxNotes)
                    throw Error("Too many pitch bends.");
                curve.push_back({int(std::round(m.getTimeStamp() * scale)), m.getPitchWheelValue()});
            }
            if (!m.isNoteOn())
                continue;
            if (!e->noteOffObject)
                throw Error("MIDI note has no release.");
            int begin = int(std::round(m.getTimeStamp() * scale));
            int end = int(std::round(e->noteOffObject->message.getTimeStamp() * scale));
            auto& notes = groups.at(m.getChannel() - 1);
            if (end <= begin || notes.size() >= maxNotes)
                throw Error("Notes exceed 960 PPQ or 16384 notes per part.");
            notes.push_back({begin, m.getNoteNumber(), end - begin, m.getVelocity()});
        }
        for (int ch = 1; ch <= 16; ++ch) {
            if (groups[ch - 1].empty())
                continue;
            if (result.size() >= maxLanes)
                throw Error("This MIDI file contains more than 16 parts.");
            Clip clip{grid, int(std::ceil(ticks / grid.ticks())), std::move(groups[ch - 1])};
            clip.drums = ch == 10;
            clip.bends = std::move(bends[ch - 1]);
            result.push_back({std::make_shared<Clip>(std::move(clip)), ch, name, generalMidi});
        }
    }
    if (result.empty())
        throw Error("No MIDI notes found.");
    return result;
}
Clip readMidi(std::span<const std::uint8_t> bytes, Grid grid) {
    auto parts = splitMidi(bytes, grid);
    if (parts.size() != 1)
        throw Error("Choose a single part.");
    return *parts.front().clip;
}
} // namespace afterbar
