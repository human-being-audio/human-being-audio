// SPDX-License-Identifier: GPL-3.0-or-later
#include "hba/dsp/song_loop.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using Catch::Approx;
using hba::dsp::SongLoop;

TEST_CASE("A position counted past a loop's end is in the loop's next pass", "[dsp][transport]") {
    constexpr SongLoop loop{2.0, 3.5};
    CHECK(loop.pass(0.0) == 0); // the song on its way in
    CHECK(loop.place(0.0) == 0.0);
    CHECK(loop.pass(3.4) == 0);
    CHECK(loop.pass(3.5) == 1);
    CHECK(loop.pass(3.5 - 1.0e-12) == 1); // a host's rounding
    CHECK(loop.place(3.75) == Approx(2.25));
    CHECK(loop.pass(5.0) == 2);
    CHECK(loop.place(5.25) == Approx(2.25));
}

TEST_CASE("No counted-on position is placed before its loop's start", "[dsp][transport]") {
    for (const SongLoop loop : {SongLoop{1.0 / 3.0, 0.7}, {5.1, 5.35}, {1000.1, 1001.3}})
        for (int pass = 1; pass < 200; ++pass) {
            const double turn = loop.start + pass * loop.length();
            for (const double off : {-1.0e-12, 0.0, 1.0e-12}) {
                CAPTURE(loop.start, loop.end, pass, off);
                CHECK(loop.pass(turn + off) == pass);
                CHECK(loop.place(turn + off) >= loop.start);
                CHECK(loop.place(turn + off) == Approx(loop.start).margin(1.0e-9));
            }
        }
}

TEST_CASE("A loop too short to hold a note, or behind the song, is not gone round", "[dsp][transport]") {
    CHECK(SongLoop{1.0, 2.0}.from(0.0).on());
    CHECK(SongLoop{1.0, 2.0}.from(1.5).on());
    CHECK_FALSE(SongLoop{1.0, 2.0}.from(2.0).on());
    CHECK_FALSE(SongLoop{1.0, 2.0}.from(7.0).on());
    CHECK_FALSE(SongLoop{1.0, 1.001}.from(1.0).on());
    CHECK_FALSE(SongLoop{2.0, 1.0}.from(0.0).on());
    CHECK_FALSE(SongLoop{}.from(0.0).on());
    CHECK(SongLoop{}.pass(9.0) == 0);
    CHECK(SongLoop{}.place(9.0) == 9.0);
}

TEST_CASE("A host going back round its loop is told from one that jumps", "[dsp][transport]") {
    constexpr SongLoop loop{4.0, 8.0};
    CHECK(loop.turns(4.1, 8.1) == 1);
    CHECK(loop.turns(8.1, 8.1) == 0);  // it played on
    CHECK(loop.turns(4.0, 7.95) == 1); // a tempo change moved the turn
    CHECK(loop.turns(4.0, 6.0) == 0);  // a jump to the loop's start
    CHECK(SongLoop{4.0, 4.5}.turns(4.1, 5.1) == 2);
    CHECK(SongLoop{}.turns(0.0, 8.0) == 0);
    // Running a block past the end, one host goes back as far beyond the start and another to the start itself.
    CHECK_FALSE(loop.restarted(4.1, 8.1));
    CHECK(loop.restarted(4.0, 8.1));
    CHECK_FALSE(loop.restarted(4.0, 8.0));
}
