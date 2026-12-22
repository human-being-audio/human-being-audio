// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/core/scala.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <string>
#include <utility>

using Catch::Approx;

namespace {

constexpr const char* k19TetScl = R"(! 19-tet.scl
!
19-tone equal temperament
 19
!
 63.157894736842105
 126.31578947368421
 189.47368421052633
 252.63157894736841
 315.78947368421052
 378.94736842105266
 442.10526315789474
 505.26315789421055
 568.42105263157896
 631.57894736842104
 694.73684210526324
 757.89473684210532
 821.05263157894740
 884.21052631578948
 947.36842105263156
 1010.5263157894737
 1073.6842105263158
 1136.8421052631579
 2/1
)";

constexpr const char* kFiveLimitJiScl = R"(! ji_5limit.scl
5-limit Just Intonation (12-tone)
 12
!
 16/15  minor second
 9/8    major second
 6/5    minor third
 5/4    major third
 4/3    fourth
 45/32  augmented fourth
 3/2    fifth
 8/5    minor sixth
 5/3    major sixth
 9/5    minor seventh
 15/8   major seventh
 2/1    octave
)";

constexpr const char* kBohlenPierceScl = R"(! bohlen-pierce.scl
Bohlen-Pierce equal tritave (13 steps to 3/1)
 13
!
 146.304231
 292.608462
 438.912692
 585.216923
 731.521154
 877.825385
 1024.129615
 1170.433846
 1316.738077
 1463.042308
 1609.346538
 1755.650769
 3
)";

constexpr const char* kWhiteKeysKbm = R"(! white_keys.kbm
! Map 7-note scale onto white keys, unmapping black keys
12
24
108
60
60
261.6255653
7
0
x
1
x
2
3
x
4
x
5
x
6
)";

} // namespace

TEST_CASE("Scala parser computes exact 19-TET frequencies with 19-key octave", "[core][scala]") {
    const auto parsed = hba::core::parseScl(k19TetScl);
    REQUIRE(parsed.ok());
    CHECK(parsed.value->description == "19-tone equal temperament");
    CHECK(parsed.value->noteCount() == 19);
    CHECK(parsed.value->periodRatio() == Approx(2.0).margin(1e-12));

    const auto table = hba::core::buildTuningTable(*parsed.value);
    CHECK(table.custom);
    // Default KBM anchors MIDI 69 (A4) to 440 Hz.
    CHECK(table.noteToHz(69) == Approx(440.0).margin(1e-10));
    // 19 keys above A4 is an exact octave (880 Hz); 19 keys below is 220 Hz.
    CHECK(table.noteToHz(69 + 19) == Approx(880.0).margin(1e-9));
    CHECK(table.noteToHz(69 - 19) == Approx(220.0).margin(1e-9));
    // One step above A4 is 2^(1/19).
    CHECK(table.noteToHz(70) / table.noteToHz(69) == Approx(std::exp2(1.0 / 19.0)).margin(1e-7));
}

TEST_CASE("Scala parser handles 5-limit Just Intonation ratios and inline pitch comments", "[core][scala]") {
    const auto parsed = hba::core::parseScl(kFiveLimitJiScl);
    REQUIRE(parsed.ok());
    CHECK(parsed.value->noteCount() == 12);

    const auto table = hba::core::buildTuningTable(*parsed.value);
    // A4 (69) is 5/3 above C4 (60) -> C4 = 440 / (5/3) = 264 Hz exact.
    CHECK(table.noteToHz(69) == Approx(440.0).margin(1e-10));
    CHECK(table.noteToHz(60) == Approx(264.0).margin(1e-10));
    CHECK(table.noteToHz(64) == Approx(330.0).margin(1e-10)); // 5/4 * 264
    CHECK(table.noteToHz(67) == Approx(396.0).margin(1e-10)); // 3/2 * 264
    CHECK(table.noteToHz(72) == Approx(528.0).margin(1e-10)); // 2/1 * 264

    // Reference pitch scaling (A4 = 432 Hz).
    const auto table432 = hba::core::buildTuningTable(*parsed.value, hba::core::ScalaKbm::standard(), 432.0);
    CHECK(table432.noteToHz(69) == Approx(432.0).margin(1e-10));
    CHECK(table432.noteToHz(64) / table432.noteToHz(60) == Approx(5.0 / 4.0).margin(1e-12));
}

TEST_CASE("Scala parser handles non-octave Bohlen-Pierce integer tritave period 3", "[core][scala]") {
    const auto parsed = hba::core::parseScl(kBohlenPierceScl);
    REQUIRE(parsed.ok());
    CHECK(parsed.value->noteCount() == 13);
    CHECK(parsed.value->periodRatio() == Approx(3.0).margin(1e-12));

    const auto table = hba::core::buildTuningTable(*parsed.value);
    CHECK(table.noteToHz(69) == Approx(440.0).margin(1e-10));
    CHECK(table.noteToHz(69 + 13) == Approx(1320.0).margin(1e-9)); // exact 3:1 tritave
}

TEST_CASE("Scala .kbm maps white keys, unmaps black keys, enforces note range, and sets custom reference",
          "[core][scala]") {
    constexpr const char* kSevenNoteJust = R"(! 7-note major JI
7-note JI major
 7
!
 9/8
 5/4
 4/3
 3/2
 5/3
 15/8
 2/1
)";
    const auto scl = hba::core::parseScl(kSevenNoteJust);
    const auto kbm = hba::core::parseKbm(kWhiteKeysKbm);
    REQUIRE(scl.ok());
    REQUIRE(kbm.ok());
    CHECK(kbm.value->mapSize == 12);
    CHECK(kbm.value->firstNote == 24);
    CHECK(kbm.value->lastNote == 108);

    const auto table = hba::core::buildTuningTable(*scl.value, *kbm.value);
    // Out-of-range keys are unmapped.
    CHECK_FALSE(table.isMapped(23));
    CHECK(table.isMapped(24));
    CHECK(table.isMapped(108));
    CHECK_FALSE(table.isMapped(109));

    // Black keys in C4..B4 are unmapped ('x').
    CHECK(table.isMapped(60));
    CHECK_FALSE(table.isMapped(61));
    CHECK(table.isMapped(62));
    CHECK_FALSE(table.isMapped(63));
    CHECK(table.isMapped(64));
    CHECK(table.isMapped(65));
    CHECK_FALSE(table.isMapped(66));

    // White keys play exact 5-limit JI anchored at C4 = 261.6255653 Hz.
    CHECK(table.noteToHz(60) == Approx(261.6255653).margin(1e-7));
    CHECK(table.noteToHz(62) == Approx(261.6255653 * 9.0 / 8.0).margin(1e-6));
    CHECK(table.noteToHz(64) == Approx(261.6255653 * 5.0 / 4.0).margin(1e-6));
    CHECK(table.noteToHz(67) == Approx(261.6255653 * 3.0 / 2.0).margin(1e-6));
    CHECK(table.noteToHz(72) == Approx(261.6255653 * 2.0).margin(1e-6));
}

TEST_CASE("Scala .kbm honors formal octave greater than or less than the scale length", "[core][scala]") {
    constexpr const char* k12TetScl = R"(! 12-tet.scl
12-TET
 12
!
 100.0
 200.0
 300.0
 400.0
 500.0
 600.0
 700.0
 800.0
 900.0
 1000.0
 1100.0
 2/1
)";
    constexpr const char* kDoubleOctaveKbm = R"(! 12-key map repeating every 24 scale degrees (2 octaves)
12
0
127
60
60
261.6255653
24
0
1
2
3
4
5
6
7
8
9
10
11
)";
    constexpr const char* kFifthRepeatKbm = R"(! 12-key map repeating every 7 scale degrees
12
0
127
60
60
261.6255653
7
0
1
2
3
4
5
6
7
8
9
10
11
)";
    const auto scl = hba::core::parseScl(k12TetScl);
    const auto kbm24 = hba::core::parseKbm(kDoubleOctaveKbm);
    const auto kbm7 = hba::core::parseKbm(kFifthRepeatKbm);
    REQUIRE(scl.ok());
    REQUIRE(kbm24.ok());
    REQUIRE(kbm7.ok());

    const auto t24 = hba::core::buildTuningTable(*scl.value, *kbm24.value);
    CHECK(t24.noteToHz(72) / t24.noteToHz(60) == Approx(4.0).margin(1e-9));
    CHECK(t24.noteToHz(48) / t24.noteToHz(60) == Approx(0.25).margin(1e-9));

    const auto t7 = hba::core::buildTuningTable(*scl.value, *kbm7.value);
    CHECK(t7.noteToHz(72) / t7.noteToHz(60) == Approx(std::exp2(7.0 / 12.0)).margin(1e-9));
    CHECK(t7.noteToHz(84) / t7.noteToHz(60) == Approx(std::exp2(14.0 / 12.0)).margin(1e-9));
}

TEST_CASE("Scala parser reads every pitch line the format lists as valid", "[core][scala]") {
    // https://www.huygens-fokker.org/scala/scl_format.html
    const std::pair<const char*, double> lines[] = {
        {"81/64", 81.0 / 64.0},
        {"408.0", std::exp2(408.0 / 1200.0)},
        {"408.", std::exp2(408.0 / 1200.0)},
        {"5", 5.0},
        {"-5.0", std::exp2(-5.0 / 1200.0)},
        {"10/20", 0.5},
        {"100.0 cents", std::exp2(100.0 / 1200.0)},
        {"100.0 C#", std::exp2(100.0 / 1200.0)},
        {" 5/4   E\\", 1.25},
    };
    for (const auto& [line, ratio] : lines) {
        CAPTURE(line);
        const auto parsed = hba::core::parseScl("one pitch and its octave\n2\n" + std::string(line) + "\n2/1\n");
        REQUIRE(parsed.ok());
        REQUIRE(parsed.value->noteCount() == 2);
        CHECK(parsed.value->ratios[1] == Approx(ratio).epsilon(1e-12));
        const auto table = hba::core::buildTuningTable(*parsed.value);
        CHECK(table.noteToHz(61) / table.noteToHz(60) == Approx(ratio).epsilon(1e-9));
        CHECK(table.noteToHz(62) / table.noteToHz(60) == Approx(2.0).epsilon(1e-9));
    }
}

TEST_CASE("A long tuning name or description is never cut inside a character", "[core][scala]") {
    const std::string ascii(26, 'a');
    const hba::core::ScalaScale unnamed;
    CHECK(hba::core::displayNameFromScl(ascii + "bcd", unnamed) == ascii + "b\xe2\x80\xa6");
    // The limit falls after the first byte of a two-byte, a three-byte and a four-byte character.
    for (const char* character : {"\xc3\xa9", "\xe2\x99\xad", "\xf0\x9d\x84\xab"}) {
        CAPTURE(character);
        CHECK(hba::core::displayNameFromScl(ascii + character + " tuning", unnamed) == ascii + "\xe2\x80\xa6");

        const std::string line = std::string(127, 'a');
        const auto parsed = hba::core::parseScl(line + character + "\n0\n");
        REQUIRE(parsed.ok());
        CHECK(parsed.value->description == line);
    }
}

TEST_CASE("Scala parsers reject malformed, zero-denominator, negative, and oversized inputs cleanly", "[core][scala]") {
    CHECK_FALSE(hba::core::parseScl("").ok());
    CHECK_FALSE(hba::core::parseScl("only one line\n").ok());
    CHECK_FALSE(hba::core::parseScl("bad count\nnot-a-number\n").ok());
    CHECK_FALSE(hba::core::parseScl("truncated\n3\n100.0\n200.0\n").ok());
    CHECK_FALSE(hba::core::parseScl("zero den\n1\n3/0\n").ok());
    CHECK_FALSE(hba::core::parseScl("negative ratio\n2\n-3/2\n2/1\n").ok());
    CHECK_FALSE(hba::core::parseScl("negative period\n1\n-100.0\n").ok());
    CHECK_FALSE(hba::core::parseScl("cents out of range\n2\n-120001.0\n2/1\n").ok());
    CHECK_FALSE(hba::core::parseScl(std::string(hba::core::kMaxScalaBytes + 1u, 'a')).ok());

    CHECK_FALSE(hba::core::parseKbm("").ok());
    CHECK_FALSE(hba::core::parseKbm("0\n0\n127\n60\n69\n").ok());
    CHECK_FALSE(hba::core::parseKbm("0\n80\n40\n60\n69\n440.0\n12\n").ok());
    CHECK_FALSE(hba::core::parseKbm("0\n0\n127\n60\n69\n0.0\n12\n").ok());
    CHECK_FALSE(hba::core::parseKbm("2\n0\n127\n60\n69\n440.0\n12\n0\nbogus\n").ok());
}
