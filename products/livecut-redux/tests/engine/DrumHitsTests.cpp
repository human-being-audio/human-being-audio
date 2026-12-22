// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/DrumHits.h"
#include "engine/AllocationCounter.h"
#include "engine/LabelledBreak.h"
#include "engine/PerformanceReader.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdlib>
#include <map>
#include <string>
#include <vector>

using namespace livecut::engine;
using livecut::engine::testing::AllocationCounter;
using livecut::engine::testing::LabelledBreak;

namespace {
using Kit = LabelledBreak::Kit;

constexpr Drum truth(char drum) { return drum == 'K' ? Drum::kick : drum == 'S' ? Drum::snare : Drum::other; }

constexpr char name(Drum drum) {
    return drum == Drum::kick || drum == Drum::layered ? 'K' : drum == Drum::snare ? 'S' : 'h';
}

std::vector<std::string_view> repeated(std::initializer_list<std::string_view> bars, int times) {
    std::vector<std::string_view> out;
    for (int i = 0; i < times; ++i)
        out.insert(out.end(), bars);
    return out;
}

// What Flip laid over a beat: the drum struck where each slice comes from, and the frame it plays at.
struct Laid {
    std::string struck;
    std::vector<std::int64_t> at;
    bool liveHead = true;
};

// Plays `drums` through one reader in beats of `n` frames. `moveAt` gives the move of each.
template <typename MoveAt>
std::vector<Laid> play(const LabelledBreak& drums, int n, MoveAt moveAt, std::vector<float>* out = nullptr) {
    PerformanceReader reader;
    reader.prepare(LabelledBreak::rate);
    std::vector<Laid> beats;
    for (int beat = 0; (beat + 1) * n <= std::ssize(drums.samples); ++beat) {
        const PerformanceMove move = moveAt(beat);
        Laid laid;
        for (int age = 0; age < n; ++age) {
            const float x = drums.samples[static_cast<std::size_t>(beat * n + age)];
            const auto y = reader.process({x, x}, move, age, n);
            if (move.active && age < n / 9 && y.left != x)
                laid.liveHead = false;
            if (out != nullptr)
                out->push_back(y.left);
        }
        for (const auto& slice : reader.flipped()) {
            laid.struck += drums.struckAt(slice.source);
            laid.at.push_back(static_cast<std::int64_t>(beat) * n + slice.start);
        }
        beats.push_back(laid);
    }
    return beats;
}

// Every pattern, reach and shuffle of Flip in turn, one a beat from the third bar.
PerformanceMove every(int beat, lc::FlipHits hits, bool end = false) {
    const int turn = beat / 4 - 2 + (beat % 4) * 7;
    PerformanceMove m{};
    m.active = beat >= 8;
    m.mode = Gesture::flip;
    m.x = static_cast<float>(turn % 5) / 4;
    m.y = static_cast<float>(turn / 5 % 4) / 3;
    m.variant = turn / 20 % 3;
    m.end = end;
    m.hits = hits;
    return m;
}
constexpr int everyBars = 62; // two to listen to, then sixty for five patterns, four reaches and three shuffles

// The snares Flip put where the break has none and those it took away, from one beat on.
struct SnaresMoved {
    int stray = 0, lost = 0, laid = 0;
};
SnaresMoved snaresMoved(const LabelledBreak& drums, int n, lc::FlipHits hits, std::int64_t from) {
    const auto snare = [](char drum) { return drum == 'S' || drum == 'B'; };
    SnaresMoved out;
    const auto beats = play(drums, n, [&](int beat) { return every(beat, hits); });
    for (std::int64_t beat = from; beat < std::ssize(beats); ++beat) {
        const auto& laid = beats[static_cast<std::size_t>(beat)];
        CHECK(laid.liveHead);
        out.laid += laid.at.empty() ? 0 : 1;
        for (std::size_t i = 0; i < laid.at.size(); ++i)
            out.stray += snare(laid.struck[i]) && !snare(drums.struckAt(laid.at[i])) ? 1 : 0;
        for (const auto& s : drums.strikes) {
            if (!snare(s.drum) || s.at < beat * n || s.at >= (beat + 1) * n)
                continue;
            bool kept = s.at < beat * n + n / 8;
            for (std::size_t i = 0; i < laid.at.size(); ++i)
                kept = kept || (snare(laid.struck[i]) && std::llabs(laid.at[i] - s.at) < LabelledBreak::rate / 200);
            out.lost += kept ? 0 : 1;
        }
    }
    return out;
}
} // namespace

TEST_CASE("Kicks, snares and hats are told apart, with and without a bass line", "[drumhits]") {
    const auto kit = GENERATE(Kit::acoustic, Kit::machine, Kit::bright);
    const auto bass = GENERATE(0., .12);
    const LabelledBreak drums(kit, repeated({"K.h.S.hgKgK.S.h.", "K.hKS.h.h.K.Sgh."}, 8), bass);
    DrumHits hits;
    hits.prepare(LabelledBreak::rate);
    std::map<std::int64_t, char> heard;
    for (std::size_t i = 0; i < drums.samples.size(); ++i) {
        const float x = drums.samples[i];
        hits.process({x, x}, static_cast<std::int64_t>(i));
        const auto& hit = hits.latest();
        if (hit.held())
            heard[hit.at] = name(hits.drum(hit));
    }
    // Each drum by its true name, then what it was called: a dash for one that passed unheard.
    std::map<std::string, int> calls;
    const int settled = 32 * drums.sixteenth;
    for (const auto& s : drums.strikes) {
        if (s.at < settled || s.at + 4000 > std::ssize(drums.samples))
            continue;
        char called = '-';
        for (const auto& [at, drum] : heard)
            if (std::llabs(at - s.at) < LabelledBreak::rate / 100)
                called = drum;
        ++calls[{s.drum, called}];
    }
    std::string told;
    for (const auto& [call, times] : calls)
        told += call + ' ' + std::to_string(times) + "  ";
    CAPTURE(static_cast<int>(kit), bass, told);
    // A ghost or a hat may pass unheard. It is never a kick or a backbeat.
    for (const auto* wrong : {"KS", "Kh", "K-", "SK", "Sh", "S-", "hK", "hS", "gK", "gS"})
        CHECK(calls[wrong] == 0);
    CHECK(calls["KK"] > 20);
    CHECK(calls["SS"] > 20);
}

TEST_CASE("A drum has no name until more than its stick has been heard", "[drumhits]") {
    const LabelledBreak drums(Kit::bright, {"K...S...K...S..."});
    DrumHits hits;
    hits.prepare(LabelledBreak::rate);
    for (std::size_t i = 0; i < drums.samples.size(); ++i) {
        hits.process({drums.samples[i], drums.samples[i]}, static_cast<std::int64_t>(i));
        const auto& hit = hits.latest();
        const auto heard = static_cast<std::int64_t>(i) - hit.at;
        if (hit.held() && heard < LabelledBreak::rate / 30)
            REQUIRE(hits.drum(hit) == Drum::other);
        if (hit.held() && heard == LabelledBreak::rate / 25 && drums.struckAt(hit.at) != '.')
            CHECK(name(hits.drum(hit)) == drums.struckAt(hit.at));
    }
}

TEST_CASE("A snare on a kick is told from the plain kicks around it", "[drumhits]") {
    const auto kit = GENERATE(Kit::acoustic, Kit::machine, Kit::bright);
    const auto bass = GENERATE(0., .12);
    const LabelledBreak drums(kit, repeated({"K.h.B.h.K.h.B.h."}, 8), bass);
    DrumHits hits;
    hits.prepare(LabelledBreak::rate);
    int plain = 0, layered = 0;
    CAPTURE(static_cast<int>(kit), bass);
    for (std::int64_t i = 0; i < std::ssize(drums.samples); ++i) {
        const float x = drums.samples[static_cast<std::size_t>(i)];
        hits.process({x, x}, i);
        const auto& hit = hits.latest();
        if (!hit.held() || i - hit.at != LabelledBreak::rate / 20 || hit.at < std::ssize(drums.samples) / 4)
            continue;
        const char struck = drums.struckAt(hit.at);
        if (struck == 'K' || struck == 'B')
            CHECK(hits.drum(hit) == (struck == 'B' ? Drum::layered : Drum::kick));
        plain += struck == 'K' ? 1 : 0;
        layered += struck == 'B' ? 1 : 0;
    }
    CHECK(plain == 12);
    CHECK(layered == 12);
}

TEST_CASE("A steady bass note is not a drum", "[drumhits]") {
    DrumHits hits;
    hits.prepare(48000);
    int found = 0;
    for (int i = 0; i < 96000; ++i) {
        const auto x = static_cast<float>(.5 * std::sin(i * 2 * std::numbers::pi * 55 / 48000));
        if (hits.process({x, x}, i) && i > 4800)
            ++found;
    }
    CHECK(found == 0);
}

TEST_CASE("Flip on Backbeat keeps every snare of the break where it was and adds none", "[drumhits][flip]") {
    const auto kit = GENERATE(Kit::acoustic, Kit::machine, Kit::bright);
    // Two and four, bare, over a kick on every beat, then with the last one late, then three four and seven eight,
    // whose snares fall inside a quarter of the bar.
    const std::string_view bar = GENERATE("K.h.S.hgKgK.S.h.", "K...S.....K.S...", "K.h.B.h.K.h.B.h.",
                                          "K.h.S.hgKgK.h.S.", "K.h.S.hgK.h.", "K.h.S.hgK.S.h.");
    const LabelledBreak drums(kit, repeated({bar}, everyBars));
    const int n = static_cast<int>(bar.size()) * drums.sixteenth / 4;
    const auto backbeat = snaresMoved(drums, n, lc::FlipHits::backbeat, 8);
    const auto any = snaresMoved(drums, n, lc::FlipHits::any, 8);
    CAPTURE(static_cast<int>(kit), bar, any.stray, any.lost);
    CHECK(backbeat.stray == 0);
    CHECK(backbeat.lost == 0);
    CHECK(backbeat.laid == 4 * (everyBars - 2));
    CHECK(any.stray + any.lost > 40);
}

TEST_CASE("Flip on Backbeat keeps a late snare that lands on a kick", "[drumhits][flip]") {
    const auto kit = GENERATE(Kit::acoustic, Kit::machine, Kit::bright);
    const LabelledBreak drums(kit, repeated({"K.h.B.hgKgK.h.B."}, everyBars));
    const auto moved = snaresMoved(drums, 4 * drums.sixteenth, lc::FlipHits::backbeat, 8);
    // Its snare is soft enough under its kick to pass for the kick alone about once in twenty-five.
    const int misheard = kit == Kit::acoustic ? 2 * (everyBars - 2) / 10 : 0;
    CAPTURE(static_cast<int>(kit));
    CHECK(moved.lost <= misheard / 4);
    CHECK(moved.stray <= misheard);
}

TEST_CASE("Flip on Backbeat learns a phrase whose bars differ", "[drumhits][flip]") {
    const auto kit = GENERATE(Kit::acoustic, Kit::machine, Kit::bright);
    struct Phrase {
        std::vector<std::string_view> bars;
        int learned; // the beat from which it has heard the phrase come round, and one bar more to be sure of it
    };
    const Phrase phrase =
        GENERATE(Phrase{{"K.h.S.hgKgK.S.h.", "K.h.S.h.K.K.h.S."}, 12},
                 Phrase{{"K.K.S.hghgK.S.h.", "K.K.S.hghgK.S.h.", "K.K.S.hghgK.h.S.", "h.K.h.S.hgK.h.S."}, 20});
    std::vector<std::string_view> bars;
    while (std::ssize(bars) < everyBars)
        bars.insert(bars.end(), phrase.bars.begin(), phrase.bars.end());
    const LabelledBreak drums(kit, bars);
    const auto moved = snaresMoved(drums, 4 * drums.sixteenth, lc::FlipHits::backbeat, phrase.learned);
    CAPTURE(static_cast<int>(kit), phrase.bars.size());
    CHECK(moved.stray == 0);
    CHECK(moved.lost == 0);
}

TEST_CASE("A snare played ahead of the beat keeps its attack through Flip on Backbeat", "[drumhits][flip]") {
    const auto kit = GENERATE(Kit::acoustic, Kit::machine, Kit::bright);
    const LabelledBreak drums(kit, repeated({"K.h.s.hgKgK.s.h."}, everyBars));
    std::vector<float> out;
    const int n = 4 * drums.sixteenth;
    play(drums, n, [](int beat) { return every(beat, lc::FlipHits::backbeat); }, &out);
    int cut = 0, heard = 0;
    for (const auto& s : drums.strikes) {
        if (s.drum != 'S' || s.at < 8 * n)
            continue;
        ++heard;
        const auto from = static_cast<std::size_t>(s.at);
        cut += std::equal(out.begin() + s.at, out.begin() + s.at + n / 8, drums.samples.begin() + s.at) &&
                       drums.samples[from + 8] != 0
                   ? 0
                   : 1;
    }
    CAPTURE(static_cast<int>(kit));
    CHECK(heard == 2 * (everyBars - 2));
    CHECK(cut == 0);
}

TEST_CASE("Flip on Backbeat gives a beat back the snare it lost", "[drumhits][flip]") {
    const auto kit = GENERATE(Kit::acoustic, Kit::machine, Kit::bright);
    // Every sixth bar has no snares, which is no phrase of one, two or four bars.
    const auto bare = [](int bar) { return bar % 6 == 5; };
    std::vector<std::string_view> bars;
    int without = 0;
    for (int i = 0; i < everyBars; ++i) {
        bars.push_back(bare(i) ? "K.h.h.h.K.K.h.h." : "K.h.S.h.K.K.S.h.");
        without += bare(i) ? 1 : 0;
    }
    const LabelledBreak drums(kit, bars);
    const auto beats = play(drums, 4 * drums.sixteenth, [&](int beat) {
        auto m = every(beat, lc::FlipHits::backbeat);
        m.active = m.active && bare(beat / 4) && beat % 2 == 1;
        return m;
    });
    int restored = 0, asked = 0;
    for (std::size_t beat = 8; beat < beats.size(); ++beat) {
        if (beats[beat].struck.empty())
            continue;
        ++asked;
        restored += beats[beat].struck.front() == 'S' && std::ranges::count(beats[beat].struck, 'S') == 1 ? 1 : 0;
    }
    CAPTURE(static_cast<int>(kit));
    CHECK(asked == 2 * without);
    CHECK(restored == asked);
}

TEST_CASE("The last beat of a phrase is a snare fill", "[drumhits][flip]") {
    const auto kit = GENERATE(Kit::acoustic, Kit::machine, Kit::bright);
    const LabelledBreak drums(kit, repeated({"K.h.S.hgKgK.S.h."}, everyBars));
    for (const auto& beat :
         play(drums, 4 * drums.sixteenth, [](int b) { return every(b, lc::FlipHits::backbeat, true); }))
        if (!beat.struck.empty())
            CHECK(beat.struck.front() == 'S');
}

TEST_CASE("Flip on Backbeat still rearranges a loop that is all snares", "[drumhits][flip]") {
    const LabelledBreak drums(Kit::machine, repeated({"S.S.S.S.S.S.S.S."}, 6));
    const auto beats = play(drums, 4 * drums.sixteenth, [](int b) { return every(b, lc::FlipHits::backbeat); });
    for (std::size_t beat = 8; beat < beats.size(); ++beat)
        CHECK_FALSE(beats[beat].at.empty());
}

TEST_CASE("Flip lays only the drums it is asked for, or leaves the beat alone", "[drumhits][flip]") {
    const auto kit = GENERATE(Kit::acoustic, Kit::machine, Kit::bright);
    const LabelledBreak drums(kit, repeated({"K.h.S.hgKgK.S.h."}, everyBars));
    const LabelledBreak hats(kit, repeated({"h.h.h.h.h.h.h.h."}, 6));
    for (const auto [hits, drum] : {std::pair{lc::FlipHits::kicks, Drum::kick},
                                    {lc::FlipHits::snares, Drum::snare},
                                    {lc::FlipHits::hats, Drum::other}}) {
        int laid = 0, wrong = 0;
        for (const auto& beat : play(drums, 4 * drums.sixteenth, [&](int b) { return every(b, hits); }))
            for (const char struck : beat.struck) {
                ++laid;
                wrong += truth(struck) == drum ? 0 : 1;
            }
        CAPTURE(static_cast<int>(kit), static_cast<int>(hits));
        CHECK(laid >= 4 * (everyBars - 2));
        CHECK(wrong == 0);
        if (drum != Drum::other)
            for (const auto& beat : play(hats, 4 * hats.sixteenth, [&](int b) { return every(b, hits); }))
                CHECK(beat.struck.empty());
    }
}

TEST_CASE("Flip takes a snare on a kick only when the break has no plain one", "[drumhits][flip]") {
    const auto kit = GENERATE(Kit::acoustic, Kit::machine, Kit::bright);
    const LabelledBreak both(kit, repeated({"K.h.B.h.K.h.S.h."}, everyBars));
    const LabelledBreak layers(kit, repeated({"K.h.B.h.K.h.B.h."}, everyBars));
    CAPTURE(static_cast<int>(kit));
    int laid = 0;
    for (const auto& beat : play(both, 4 * both.sixteenth, [](int b) { return every(b, lc::FlipHits::snares); }))
        for (const char struck : beat.struck) {
            CHECK(struck == 'S');
            ++laid;
        }
    CHECK(laid >= 4 * (everyBars - 2));
    laid = 0;
    for (const auto& beat : play(layers, 4 * layers.sixteenth, [](int b) { return every(b, lc::FlipHits::snares); }))
        for (const char struck : beat.struck) {
            CHECK(struck == 'B');
            ++laid;
        }
    CHECK(laid >= 4 * (everyBars - 2));
}

TEST_CASE("Remembering and placing drums never allocates", "[drumhits][flip][allocation]") {
    const LabelledBreak drums(Kit::acoustic, repeated({"K.h.S.hgKgK.S.h."}, 4));
    PerformanceReader reader;
    reader.prepare(LabelledBreak::rate);
    const AllocationCounter counter;
    for (int i = 0; i < std::ssize(drums.samples); ++i) {
        const float x = drums.samples[static_cast<std::size_t>(i)];
        reader.process({x, x}, every(i / (4 * drums.sixteenth), lc::FlipHits::backbeat), i % (4 * drums.sixteenth),
                       4 * drums.sixteenth);
    }
    CHECK(counter.count() == 0);
}

TEST_CASE("Flip's free drums take the beat's feel, and the snares it keeps do not", "[drumhits][flip]") {
    const LabelledBreak drums(Kit::machine, repeated({"K.h.S.hgKgK.S.h."}, 6));
    const int n = 8 * drums.sixteenth;
    PerformanceReader reader;
    reader.prepare(LabelledBreak::rate);
    PerformanceReader::Feel feel;
    for (std::size_t i = 1; i < feel.kEighths; ++i) {
        feel.place[i] += .03;
        feel.gain[i] = .5f;
    }
    reader.follow(feel);
    int free = 0, kept = 0;
    for (int beat = 0; (beat + 1) * n <= std::ssize(drums.samples); ++beat) {
        const auto move = every(beat, lc::FlipHits::backbeat);
        std::vector<float> out;
        for (int age = 0; age < n; ++age) {
            const float x = drums.samples[static_cast<std::size_t>(beat * n + age)];
            out.push_back(reader.process({x, x}, move, age, n).left);
        }
        for (const auto& slice : reader.flipped()) {
            const bool snare = slice.drum == Drum::snare;
            const double eighths = 8. * slice.start / n - (snare ? 0 : 8 * .03);
            CHECK(std::abs(eighths - std::round(eighths)) < .01);
            CHECK(slice.gain == (snare ? 1.f : .5f));
            const auto at = static_cast<std::size_t>(slice.source) + 200;
            CHECK(out[static_cast<std::size_t>(slice.start) + 200] == drums.samples[at] * slice.gain);
            ++(snare ? kept : free);
        }
    }
    CHECK(free > 3);
    CHECK(kept > 1);
}
