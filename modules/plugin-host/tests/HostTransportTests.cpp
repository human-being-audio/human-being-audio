// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/dsp/song_loop.h>
#include <hba/host/host_transport.h>
#include <hba/host/standalone_probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <limits>

using Catch::Approx;

namespace {

struct FakeHead final : juce::AudioPlayHead {
    juce::Optional<PositionInfo> pos;
    juce::Optional<PositionInfo> getPosition() const override { return pos; }
};

struct BasicTransport {
    double bpm = 128.0;
    double ppq = 0.0;
    bool playing = false;
};

struct TimedTransport {
    double bpm = 128.0;
    double ppq = 0.0;
    bool playing = false;
    double blockSeconds = 0.2;
};

struct AnchoredTransport {
    double bpm = 128.0;
    double ppq = 0.0;
    bool hasPpq = false;
    bool playing = false;
    double barQuarters = 4.0;
    double barStart = 0.0;
};

struct LoopedTransport {
    double bpm = 128.0;
    double ppq = 0.0;
    bool playing = false;
    hba::dsp::SongLoop loop{};
};

} // namespace

TEST_CASE("readHostTransport clamps finite positive tempos, guards non-finite PPQ, and sets hasPpq",
          "[host][transport]") {
    FakeHead head;
    AnchoredTransport tr;
    CHECK_FALSE(hba::host::readHostTransport(nullptr, tr));
    CHECK_FALSE(hba::host::readHostTransport(&head, tr));
    CHECK(tr.bpm == 128.0);
    CHECK_FALSE(tr.hasPpq);

    juce::AudioPlayHead::PositionInfo info;
    info.setIsPlaying(true);
    info.setBpm(172.0);
    info.setPpqPosition(8.5);
    info.setPpqPositionOfLastBarStart(8.0);
    info.setTimeSignature(juce::AudioPlayHead::TimeSignature{7, 8});
    head.pos = info;
    REQUIRE(hba::host::readHostTransport(&head, tr));
    CHECK(tr.bpm == 172.0);
    CHECK(tr.ppq == 8.5);
    CHECK(tr.hasPpq);
    CHECK(tr.playing);
    CHECK(tr.barQuarters == Approx(3.5));
    CHECK(tr.barStart == 8.0);

    // Out-of-range positive BPM clamps to 20..400; zero or NaN leaves default untouched.
    info.setBpm(900.0);
    head.pos = info;
    REQUIRE(hba::host::readHostTransport(&head, tr));
    CHECK(tr.bpm == 400.0);

    info.setBpm(5.0);
    head.pos = info;
    REQUIRE(hba::host::readHostTransport(&head, tr));
    CHECK(tr.bpm == 20.0);

    tr = {};
    info.setBpm(0.0);
    info.setPpqPosition(std::numeric_limits<double>::quiet_NaN());
    head.pos = info;
    REQUIRE(hba::host::readHostTransport(&head, tr));
    CHECK(tr.bpm == 128.0);
    CHECK(tr.ppq == 0.0);
    CHECK_FALSE(tr.hasPpq);
    CHECK(tr.playing); // readHostTransport still plays without PPQ

    // readClockTransport requires a finite PPQ to mark playing.
    tr = {};
    REQUIRE(hba::host::readClockTransport(&head, tr));
    CHECK_FALSE(tr.playing);
}

TEST_CASE("A transport with a loop takes the host's loop points while the host loops", "[host][transport]") {
    FakeHead head;
    juce::AudioPlayHead::PositionInfo info;
    info.setIsPlaying(true);
    info.setPpqPosition(5.0);
    info.setLoopPoints(juce::AudioPlayHead::LoopPoints{4.0, 8.0});
    const auto read = [&] {
        head.pos = info;
        LoopedTransport tr;
        tr.loop = {1.0, 2.0}; // the block before's
        REQUIRE(hba::host::readHostTransport(&head, tr));
        return tr.loop;
    };
    CHECK_FALSE(read().on()); // points set, looping off
    info.setIsLooping(true);
    CHECK(read() == hba::dsp::SongLoop{4.0, 8.0});
    info.setLoopPoints(juce::AudioPlayHead::LoopPoints{4.0, std::numeric_limits<double>::quiet_NaN()});
    CHECK_FALSE(read().on());
    info.setLoopPoints({});
    CHECK_FALSE(read().on());
}

TEST_CASE("StandaloneClock advances in standalone when no host plays and yields to a host play head",
          "[host][transport]") {
    hba::host::StandaloneClock clock{120.0};
    AnchoredTransport tr;

    // Neither host nor standalone leaves transport untouched.
    CHECK_FALSE(clock.readOrAdvance(nullptr, false, tr, 48000.0, 24000));
    CHECK(tr.ppq == 0.0);
    CHECK_FALSE(tr.playing);
    CHECK_FALSE(tr.hasPpq);

    // Standalone advances 1 beat per 0.5 s at 120 BPM.
    REQUIRE(clock.readOrAdvance(nullptr, true, tr, 48000.0, 24000));
    CHECK(tr.bpm == 120.0);
    CHECK(tr.ppq == Approx(0.0));
    CHECK(tr.hasPpq);
    CHECK(tr.playing);

    BasicTransport basic;
    REQUIRE(clock.readOrAdvance(nullptr, true, basic, 48000.0, 24000));
    CHECK(basic.ppq == Approx(1.0));
    CHECK(basic.playing);

    clock.reset();
    REQUIRE(clock.readOrAdvance(nullptr, true, basic, 48000.0, 24000));
    CHECK(basic.ppq == Approx(0.0));

    // A real host play head takes precedence even if standalone is true.
    FakeHead head;
    juce::AudioPlayHead::PositionInfo info;
    info.setBpm(174.0);
    info.setPpqPosition(16.25);
    info.setIsPlaying(false);
    head.pos = info;
    REQUIRE(clock.readOrAdvance(&head, true, tr, 48000.0, 24000));
    CHECK(tr.bpm == 174.0);
    CHECK(tr.ppq == Approx(16.25));
    CHECK(tr.hasPpq);
    CHECK_FALSE(tr.playing);
}

TEST_CASE("An engine that asks for it is told how long the host's block is, whoever keeps the time",
          "[host][transport]") {
    FakeHead head;
    juce::AudioPlayHead::PositionInfo info;
    info.setBpm(174.0);
    info.setPpqPosition(16.25);
    info.setIsPlaying(true);
    head.pos = info;
    for (const juce::AudioPlayHead* playHead :
         {static_cast<const juce::AudioPlayHead*>(&head), static_cast<const juce::AudioPlayHead*>(nullptr)}) {
        TimedTransport tr;
        CHECK(hba::host::readHostTransport(playHead, tr, 48000.0, 4800) == (playHead != nullptr));
        CHECK(tr.blockSeconds == Approx(0.1));
        CHECK(hba::host::readClockTransport(playHead, tr, 48000.0, 480) == (playHead != nullptr));
        CHECK(tr.blockSeconds == Approx(0.01));
        hba::host::StandaloneClock clock{120.0};
        CHECK(clock.readOrAdvance(playHead, true, tr, 96000.0, 480));
        CHECK(tr.blockSeconds == Approx(0.005));
        CHECK(clock.readOrAdvance(playHead, true, tr, 96000.0, 0));
        CHECK(tr.blockSeconds == 0.0);
    }
}

TEST_CASE("A position with no tempo, no PPQ and not playing is no host transport", "[host][transport]") {
    const auto timeOnly = *hba::host::UntouchedHead{}.getPosition(); // JUCE's player, in an app
    FakeHead head;
    head.pos = timeOnly;
    AnchoredTransport tr;
    tr.ppq = 3.0;
    CHECK_FALSE(hba::host::readHostTransport(&head, tr));
    CHECK_FALSE(hba::host::readClockTransport(&head, tr));
    CHECK(tr.bpm == 128.0);
    CHECK(tr.ppq == 3.0);

    // So an app's own clock runs, and a plug-in's stays out of it.
    hba::host::StandaloneClock clock{120.0};
    CHECK_FALSE(clock.readOrAdvance(&head, false, tr, 48000.0, 24000));
    REQUIRE(clock.readOrAdvance(&head, true, tr, 48000.0, 24000));
    REQUIRE(clock.readOrAdvance(&head, true, tr, 48000.0, 24000));
    CHECK(tr.bpm == 120.0);
    CHECK(tr.ppq == Approx(1.0));
    CHECK(tr.playing);

    // Any one of the three is a host's transport.
    const auto reads = [&](auto set) {
        auto info = timeOnly;
        set(info);
        head.pos = info;
        AnchoredTransport read;
        return hba::host::readHostTransport(&head, read);
    };
    CHECK(reads([](auto& info) { info.setIsPlaying(true); }));
    CHECK(reads([](auto& info) { info.setBpm(174.0); }));
    CHECK(reads([](auto& info) { info.setPpqPosition(0.0); }));
    CHECK_FALSE(reads([](auto& info) { info.setBpm(0.0); }));
}
