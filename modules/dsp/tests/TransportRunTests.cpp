// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/dsp/transport_run.h>

#include <catch2/catch_test_macros.hpp>

using hba::dsp::TransportRun;

namespace {

constexpr double kBlock = 512. / 48000.;

// How far ahead of the prediction a host lands when its tempo goes from one to the other part way through a block.
double landing(double from, double to, double part, double seconds) {
    return (to - from) / 60. * (1. - part) * seconds;
}

} // namespace

TEST_CASE("A tempo that changes anywhere inside a block is the same run") {
    for (const double seconds : {64. / 48000., 512. / 48000., 4096. / 48000., 8192. / 44100.})
        for (const double from : {30., 87., 174., 300.})
            for (const double to : {30., 87., 174., 300.})
                for (const double part : {0., .5, 1.}) {
                    CAPTURE(seconds, from, to, part);
                    TransportRun run;
                    CHECK_FALSE(run.moved(0., from, seconds));
                    CHECK_FALSE(run.moved(landing(from, to, part, seconds), to, seconds));
                    CHECK_FALSE(run.moved(0., to, seconds));
                }
}

TEST_CASE("At a steady tempo a thirty-second back is a loop and a sixteenth ahead is a jump") {
    TransportRun run;
    CHECK_FALSE(run.moved(0., 120., kBlock));
    CHECK(run.moved(-.125, 120., kBlock));
    CHECK(run.moved(.25, 120., kBlock));
    CHECK_FALSE(run.moved(0., 120., kBlock));
}

TEST_CASE("A loop of a sixteenth is found through any change of tempo, wherever in the block it falls") {
    for (const double seconds : {64. / 48000., 512. / 48000., 2048. / 48000.})
        for (const double from : {30., 87., 174., 300.})
            for (const double to : {30., 87., 174., 300.})
                for (const double part : {0., .5, 1.}) {
                    CAPTURE(seconds, from, to, part);
                    TransportRun run;
                    CHECK_FALSE(run.moved(0., from, seconds));
                    CHECK(run.moved(landing(from, to, part, seconds) - .25, to, seconds));
                }
}

TEST_CASE("The block that ended is the one a tempo moved in, however long the next is and however it is cut") {
    constexpr double longBlock = 4096. / 48000., shortBlock = 64. / 48000.;
    const double late = landing(300., 87., .5, longBlock);
    TransportRun run;
    CHECK_FALSE(run.moved(0., 300., longBlock));
    CHECK_FALSE(run.moved(0., 300., longBlock)); // another slice of it
    CHECK_FALSE(run.moved(late, 87., shortBlock));
    CHECK_FALSE(run.moved(0., 300., longBlock)); // the change was at the block's end
    TransportRun other;
    CHECK_FALSE(other.moved(0., 300., shortBlock));
    CHECK(other.moved(late, 87., longBlock));
}

TEST_CASE("A loop back and a jump ahead are found while the tempo changes too") {
    for (const double beats : {-4., -.5, .5, 4.}) {
        CAPTURE(beats);
        TransportRun run;
        CHECK_FALSE(run.moved(0., 120., kBlock));
        CHECK(run.moved(beats, 100., kBlock));
    }
    // Slowing down explains a host behind the prediction, never one ahead of it.
    TransportRun run;
    CHECK_FALSE(run.moved(0., 174., kBlock));
    CHECK(run.moved(.2, 87., kBlock));
}
