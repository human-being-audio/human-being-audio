// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Preview.h"
#include "MidiOut.h"
#include <catch2/catch_test_macros.hpp>

using namespace afterbar;

static void block(Capture& capture, Preview& preview, ClickTrack& click, Clock clock, float* audio, int frames,
                  int rate, int pitch = 61) noexcept HBA_NONBLOCKING {
    BeatWindow recording, playback;
    if (capture.begin(clock, frames, rate, &recording)) {
        capture.midi(0, 144, pitch, 112);
        capture.audio(audio, audio);
        capture.end();
    }
    for (int i = 0; i < frames; ++i)
        audio[i] = 0.f;
    preview.mix(audio, nullptr, frames, rate, &playback);
    click.process(recording.end ? recording : playback, audio, nullptr, frames);
}

TEST_CASE("Capture, preview, click and route five stems without blocking") {
    float audio[1024]{};
    Preview preview;
    ClickTrack click;
    click.settings = {ClickSettings::on, 1};
    for (int rate : {44100, 48000, 96000}) {
        click.prepare(rate);
        for (int frames : {32, 127, 256, 511, 1024}) {
            Capture device;
            device.arm(1, true, rate, {}, Grid{174, 4, 4});
            for (int i = 0; i < rate * 3; i += frames)
                block(device, preview, click, {}, audio, frames, rate);
            const auto measure = rate * 240. / 174;
            REQUIRE(device.state() == State::ready);
            REQUIRE(device.take().audio.size() == size_t(std::round(2 * measure) - std::round(measure)));
            for (bool wave : {true, false}) {
                Capture capture;
                capture.arm(1, wave, rate);
                preview.start({{174, 4, 4}, 1, {{0, 36, 48, 100}, {96, 38, 32, 90}}, {}, 0, true}, rate);
                for (int i = 0; i < rate * 2; i += frames)
                    block(capture, preview, click, {true, 174, i * 174. / (60 * rate), 0., 4, 4}, audio, frames, rate,
                          61 + (i / frames) % 4);
                REQUIRE_FALSE((capture.state() != State::ready));
                auto clip = capture.take();
                REQUIRE_FALSE((wave && static_cast<int>(clip.audio.size()) != int(std::round(rate * 240. / 174))));
                REQUIRE_FALSE(
                    (!wave && clip.notes.size() != size_t(std::ceil(std::round(rate * 240. / 174) / frames))));
            }
        }
    }
    // At 96 kHz, 32 frames at 174 BPM are 0.928 ticks. Repeating one pitch cannot be represented losslessly.
    Capture collision;
    collision.arm(1, false, 96000);
    for (int i = 0; i < 96000; i += 32)
        block(collision, preview, click, {true, 174, i * 174. / (60 * 96000), 0., 4, 4}, audio, 32, 96000);
    REQUIRE_FALSE((collision.state() != State::resolutionLoss));
    Capture in;
    in.arm(1, false, 48000, {10, 1, 2, 3, 4});
    Clip stem{{120, 4, 4}, 1, {}, std::vector<float>(24000 * 2, .1f), 24000};
    stem.right.assign(stem.audio.size(), -.05f);
    preview.looping = true;
    auto source = std::make_shared<Clip>(std::move(stem));
    preview.start(
        Timeline{{source, 0, 0, 0}, {source, 0, 1, 0}, {source, 0, 2, 0}, {source, 0, 3, 0}, {source, 0, 4, 0}}, 48000,
        240);
    for (int i = 0; i < 96000; i += 512)
        block(in, preview, click, {true, 120, i / 24000., 0., 4, 4}, audio, 512, 48000);
    REQUIRE_FALSE((in.state() != State::ready || in.takeBand()[1].notes.empty()));
    MidiOut out;
    Song song;
    Clip part{song.grid, 1, {{1, 60, 500, 92}, {850, 63, 330, 110}}};
    part.bends = {{48, 10000}, {600, 8192}};
    song.lane().a = std::make_shared<Clip>(part);
    out.publish(song, Send::focus);
    int events = 0;
    for (int f = 0; f < 96000; f += 256)
        events += out.render({true, 120, f / 24000., 0., 4, 4}, 48000, 256);
    REQUIRE_FALSE((events != 6));
    out.publish(song, Send::focus, true);
    int localEvents = 0;
    click.prepare(48000);
    for (int f = 0; f < 96000; f += 256) {
        BeatWindow clock;
        localEvents += out.render({}, 48000, 256, &clock);
        click.process(clock, audio, nullptr, 256);
    }
    REQUIRE_FALSE((localEvents != events));
}
