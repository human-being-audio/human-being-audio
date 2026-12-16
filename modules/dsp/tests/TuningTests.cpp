// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/dsp/tuning.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>

using Catch::Approx;

TEST_CASE("TuningTable equal12 matches 12-TET exactly and scales cleanly with A4 reference pitch", "[dsp][tuning]") {
    const auto t440 = hba::dsp::TuningTable::equal12(440.0);
    CHECK_FALSE(t440.custom);
    CHECK(t440.noteToHz(69) == Approx(440.0).margin(1e-12));
    CHECK(t440.noteToHz(57) == Approx(220.0).margin(1e-12));
    CHECK(t440.noteToHz(81) == Approx(880.0).margin(1e-12));
    CHECK(t440.noteToHz(60) == Approx(261.6255653005986).margin(1e-10));
    CHECK(t440.noteToHz(69, 12.0) == Approx(880.0).margin(1e-10));
    CHECK(t440.noteToHz(69, -12.0) == Approx(220.0).margin(1e-10));
    for (int n = 0; n < 128; ++n) {
        CHECK(t440.isMapped(n));
        CHECK(t440.keyMidi(n) == Approx(static_cast<double>(n)).margin(1e-12));
    }

    auto t432 = hba::dsp::TuningTable::equal12(432.0);
    CHECK(t432.noteToHz(69) == Approx(432.0).margin(1e-12));
    CHECK(t432.noteToHz(81) == Approx(864.0).margin(1e-12));
    CHECK(t432.pitchToHz(69.0) == Approx(432.0).margin(1e-12));

    // Bounds & NaN safety.
    t432.setRefPitch(100.0);
    CHECK(t432.refPitchHz == Approx(hba::dsp::TuningTable::kMinRefPitchHz));
    t432.setRefPitch(900.0);
    CHECK(t432.refPitchHz == Approx(hba::dsp::TuningTable::kMaxRefPitchHz));
    t432.setRefPitch(std::numeric_limits<double>::quiet_NaN());
    CHECK(t432.refPitchHz == Approx(440.0));
}

TEST_CASE("TuningTable preserves custom note Hz without round-trip error and tracks unmapped keys", "[dsp][tuning]") {
    auto t = hba::dsp::TuningTable::equal12(440.0);
    t.custom = true;
    t.setNoteHz(60, 264.0, true);
    t.setNoteHz(61, 280.0, false);
    t.setNoteHz(64, 330.0, true);

    CHECK(t.noteToHz(60) == 264.0);
    CHECK(t.noteToHz(64) == 330.0);
    CHECK(t.noteToHz(64) / t.noteToHz(60) == Approx(1.25).margin(1e-12));
    CHECK(t.isMapped(60));
    CHECK_FALSE(t.isMapped(61));
    CHECK(t.noteToHz(60, 12.0) == Approx(528.0).margin(1e-10));
    CHECK(t.pitchToHz(t.keyMidi(64)) == Approx(330.0).margin(1e-10));
}
