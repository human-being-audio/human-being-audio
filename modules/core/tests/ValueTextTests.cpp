// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/core/note_name.h>
#include <hba/core/value_text.h>
#include <hba/dsp/pitch.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cctype>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

using hba::core::formatValueText;
using hba::core::parseValueText;
using hba::core::Unit;
using hba::core::ValueStyle;

TEST_CASE("Typed values read in every unit and spelling", "[core][value-text]") {
    const auto read = [](const char* text, ValueStyle style) { return parseValueText(text, style); };
    const ValueStyle hz{Unit::hz};
    const ValueStyle note{Unit::hz, false, true};
    CHECK(read("2.4k", hz) == 2400.0);
    CHECK(read("2.4 kHz", hz) == 2400.0);
    CHECK(read("185 Hz", hz) == 185.0);
    CHECK(read("185", hz) == 185.0);
    CHECK(!read("G3", hz).has_value()); // only a style with notes reads note names
    CHECK(read("G3", note).value() == Catch::Approx(195.9977).margin(1.0e-3));
    CHECK(read("a4", note).value() == Catch::Approx(440.0));
    CHECK(read("F#2", note).value() == Catch::Approx(92.4986).margin(1.0e-3));
    CHECK(read("Bb1", note).value() == Catch::Approx(58.2705).margin(1.0e-3));
    CHECK(read("185 Hz F#3", note) == 185.0);
    CHECK(read("+2.0 st", {Unit::semitones, true}) == 2.0);
    CHECK(read("-7 semitones", {Unit::semitones, true}) == -7.0);
    CHECK(read("90\xc2\xb0", {Unit::degrees}) == 90.0);
    CHECK(read("90 deg", {Unit::degrees}) == 90.0);
    CHECK(read("2.35x", {Unit::ratio}) == 2.35);
    CHECK(read("2.35\xc3\x97", {Unit::ratio}) == 2.35);
    CHECK(read("x2.35", {Unit::ratio}) == 2.35);
    CHECK(read("+0.50 ms", {Unit::ms, true}) == 0.5);
    CHECK(read("0.35 s", {Unit::ms}).value() == Catch::Approx(350.0));
    CHECK(read("-1.5 dB", {Unit::dB, true}) == -1.5);
    CHECK(read("\xe2\x88\x92"
               "1.5 dB",
               {Unit::dB, true}) == -1.5); // U+2212 minus
    CHECK(read("-3db", {Unit::dB, true}) == -3.0);
    CHECK(read("20%", {Unit::percent}).value() == Catch::Approx(0.2));
    CHECK(read("20", {Unit::percent}).value() == Catch::Approx(0.2));
    CHECK(read("+7.2 ct", {Unit::cents, true}) == 7.2);
    CHECK(read("1.25", {Unit::none}) == 1.25);

    CHECK(!read("", hz));
    CHECK(!read("loud", {Unit::dB}));
    CHECK(!read("20 Hz", {Unit::percent}));
    CHECK(!read("3 st", {Unit::ms}));
    CHECK(!read("1 kg", {Unit::none}));
    CHECK(!read("H3", note));
}

TEST_CASE("Values print in their unit, and nothing that is not zero reads as zero", "[core][value-text]") {
    CHECK(formatValueText(2400.0, {Unit::hz}) == "2.40 kHz");
    CHECK(formatValueText(12000.0, {Unit::hz}) == "12.0 kHz");
    CHECK(formatValueText(185.0, {Unit::hz}) == "185 Hz");
    CHECK(formatValueText(185.0, {Unit::hz, false, true}) == "185 Hz F#3");
    CHECK(formatValueText(46.2, {Unit::hz}) == "46.2 Hz");
    CHECK(formatValueText(0.5, {Unit::hz}) == "0.50 Hz");
    // A slow rate keeps two significant figures.
    CHECK(formatValueText(0.1, {Unit::hz}) == "0.10 Hz");
    CHECK(formatValueText(0.05, {Unit::hz}) == "0.050 Hz");
    CHECK(formatValueText(0.012, {Unit::hz}) == "0.012 Hz");
    CHECK(formatValueText(0.0012, {Unit::hz}) == "0.0012 Hz");
    CHECK(formatValueText(0.0996, {Unit::hz}) == "0.10 Hz");
    CHECK(formatValueText(-0.025, {Unit::hz, true}) == "-0.025 Hz");
    CHECK(formatValueText(0.0, {Unit::hz}) == "0.00 Hz");
    CHECK(formatValueText(2.0, {Unit::semitones, true}) == "+2.0 st");
    CHECK(formatValueText(19.0, {Unit::semitones}) == "19.0 st");
    CHECK(formatValueText(90.0, {Unit::degrees}) == "90\xc2\xb0");
    CHECK(formatValueText(2.35, {Unit::ratio}) == "2.35\xc3\x97");
    CHECK(formatValueText(0.5, {Unit::ms, true}) == "+0.50 ms");
    CHECK(formatValueText(35.0, {Unit::ms}) == "35.0 ms");
    CHECK(formatValueText(350.0, {Unit::ms}) == "350 ms");
    CHECK(formatValueText(1250.0, {Unit::ms}) == "1.25 s");
    CHECK(formatValueText(-1.5, {Unit::dB, true}) == "-1.5 dB");
    CHECK(formatValueText(0.2, {Unit::percent}) == "20%");
    CHECK(formatValueText(0.045, {Unit::percent}) == "4.5%");
    CHECK(formatValueText(-0.2, {Unit::percent, true}) == "-20%");
    CHECK(formatValueText(0.0, {Unit::percent, true}) == "+0.0%");
    CHECK(formatValueText(-0.0, {Unit::dB}) == "0.0 dB");
    // Small values gain decimals rather than read as zero (or as a signed zero).
    CHECK(formatValueText(-0.04, {Unit::dB, true}) == "-0.04 dB");
    CHECK(formatValueText(0.0004, {Unit::percent}) == "0.04%");
    CHECK(formatValueText(0.004, {Unit::ms}) == "0.004 ms");
    // A value that rounds up to the next tier takes it, so the text reads back to itself.
    CHECK(formatValueText(99.96, {Unit::ms}) == "100 ms");
    CHECK(formatValueText(999.6, {Unit::ms}) == "1.00 s");
    CHECK(formatValueText(9999.6, {Unit::hz}) == "10.0 kHz");
    CHECK(hba::core::unitSymbol(Unit::percent) == "%");
    CHECK(hba::core::unitSymbol(Unit::none).empty());
}

TEST_CASE("A host's round-trip noise about zero reads as zero, and only that", "[core][value-text]") {
    using hba::core::withoutRoundTripNoise;
    // Peak Mantle's Output, -24..+12 dB, at 0 dB after a host's float 0..1 round trip.
    CHECK(formatValueText(withoutRoundTripNoise(7.2e-7, -24.0, 12.0), {Unit::dB, true}) == "+0.0 dB");
    CHECK(formatValueText(withoutRoundTripNoise(-7.2e-7, -24.0, 12.0), {Unit::dB, true}) == "+0.0 dB");
    CHECK(formatValueText(withoutRoundTripNoise(-1.0e-8, -1.0, 1.0), {Unit::percent, true}) == "+0.0%");
    // Small values a control can set still show.
    CHECK(formatValueText(withoutRoundTripNoise(-0.04, -24.0, 12.0), {Unit::dB, true}) == "-0.04 dB");
    CHECK(formatValueText(withoutRoundTripNoise(0.0004, -1.0, 1.0), {Unit::percent, true}) == "+0.04%");
    // A range that starts at zero holds it exactly: its small values are not noise.
    CHECK(formatValueText(withoutRoundTripNoise(0.004, 0.0, 5000.0), {Unit::ms}) == "0.004 ms");
}

TEST_CASE("Every unit round-trips: text reads back to a value that prints the same text", "[core][value-text]") {
    const std::vector<ValueStyle> styles{
        {Unit::none},        {Unit::none, true},
        {Unit::percent},     {Unit::percent, true},
        {Unit::hz},          {Unit::hz, false, true},
        {Unit::ms},          {Unit::ms, true},
        {Unit::dB, true},    {Unit::dB},
        {Unit::semitones},   {Unit::semitones, true},
        {Unit::cents, true}, {Unit::degrees},
        {Unit::ratio},
    };
    int checked = 0;
    for (const auto& style : styles) {
        // Values over several decades either side of each unit's tiers, both signs where the style is signed.
        for (double magnitude = 1.0e-4; magnitude < 3.0e4; magnitude *= 1.37) {
            for (const double sign : {1.0, -1.0}) {
                if (sign < 0.0 && !style.sign)
                    continue;
                const double value = sign * magnitude;
                const std::string text = formatValueText(value, style);
                const auto back = parseValueText(text, style);
                INFO("unit " << static_cast<int>(style.unit) << " value " << value << " text \"" << text << "\"");
                REQUIRE(back.has_value());
                CHECK(formatValueText(*back, style) == text);
                // The text is the value to the precision it shows: within half its last digit.
                const auto dot = text.find('.');
                const auto digitsEnd = text.find_first_not_of("0123456789", dot == std::string::npos ? 0 : dot + 1);
                const int decimals = dot == std::string::npos ? 0 : static_cast<int>(digitsEnd - dot - 1);
                const double scale = style.unit == Unit::percent ? 0.01
                                     : text.find(" kHz") != std::string::npos || text.find(" s") != std::string::npos
                                         ? 1000.0
                                         : 1.0;
                CHECK(std::abs(*back - value) <= 0.5 * std::pow(10.0, -decimals) * scale * (1.0 + 1.0e-9));
                ++checked;
            }
        }
    }
    CHECK(checked > 400);
}

TEST_CASE("A frequency's note is the note of the number it prints", "[core][value-text]") {
    const ValueStyle style{Unit::hz, false, true};
    // 119.91 Hz prints as 120, which is a B2 (A#2 ends at 119.95 Hz); 3226.5 Hz prints as 3.23 kHz, a G#7.
    CHECK(formatValueText(119.91, style) == "120 Hz B2");
    CHECK(formatValueText(3226.5, style) == "3.23 kHz G#7");
    // Just either side of every note's edge from 30 Hz to 20 kHz, the text reads back to itself.
    int checked = 0;
    for (int midi = 23; midi < 136; ++midi) {
        const double edge = 440.0 * std::exp2((static_cast<double>(midi) + 0.5 - 69.0) / 12.0);
        for (const double v :
             {edge * (1.0 - 1.0e-4), edge * (1.0 + 1.0e-4), edge * (1.0 - 2.0e-3), edge * (1.0 + 2.0e-3)}) {
            const std::string text = formatValueText(v, style);
            const auto back = parseValueText(text, style);
            INFO("value " << v << " text \"" << text << "\"");
            REQUIRE(back.has_value());
            CHECK(formatValueText(*back, style) == text);
            ++checked;
        }
    }
    CHECK(checked > 400);
}

TEST_CASE("Note names and typed notes come from note_name.h and midiToHz, low notes included", "[core][value-text]") {
    namespace detail = hba::core::value_text_detail;
    for (int midi = 0; midi <= 127; ++midi) {
        const std::string name = hba::core::midiNoteName(midi);
        INFO("midi " << midi << " " << name);
        CHECK(detail::noteName(hba::dsp::midiToHz(midi)) == name);
        std::string typed = name;
        for (auto& c : typed)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        const auto hz = detail::noteHz(typed);
        REQUIRE(hz.has_value());
        CHECK(*hz == hba::dsp::midiToHz(midi));
    }
    CHECK(detail::noteName(hba::dsp::midiToHz(0)) == "C-1");
    CHECK(detail::noteName(hba::dsp::midiToHz(127)) == "G9");
    CHECK(detail::noteName(hba::dsp::midiToHz(-1)).empty()); // below MIDI's notes
    CHECK(detail::noteName(hba::dsp::midiToHz(128)).empty());
    // Below MIDI 0 the octave floors: the B under C-1 is B-2, not B-1.
    CHECK(hba::core::midiNoteName(-1) == "B-2");
    CHECK(hba::core::midiNoteName(-12) == "C-2");
    CHECK(hba::core::midiNoteName(-13) == "B-3");
}

TEST_CASE("A typed choice reads its name in any case and spacing, and a switch its on/off words",
          "[core][value-text]") {
    using hba::core::parseChoiceText;
    static constexpr std::array<std::string_view, 3> kModes{"Lowpass", "Band Pass", "High"};
    CHECK(parseChoiceText("Lowpass", kModes) == 0);
    CHECK(parseChoiceText("  lowPASS ", kModes) == 0);
    CHECK(parseChoiceText("band pass", kModes) == 1);
    CHECK(parseChoiceText("HIGH", kModes) == 2);
    CHECK(!parseChoiceText("bandpass", kModes));
    CHECK(!parseChoiceText("", kModes));
    CHECK(!parseChoiceText("on", kModes)); // a plain choice is not a switch
    CHECK(!parseChoiceText("1", kModes));

    static constexpr std::array<std::string_view, 2> kSwitch{"Off", "On"};
    CHECK(parseChoiceText("on", kSwitch) == 1);
    CHECK(parseChoiceText("OFF", kSwitch) == 0);
    for (const char* on : {"1", "true", "Yes", " ON "})
        CHECK(parseChoiceText(on, kSwitch, true) == 1);
    for (const char* off : {"0", "False", "no", "off"})
        CHECK(parseChoiceText(off, kSwitch, true) == 0);
    CHECK(!parseChoiceText("maybe", kSwitch, true));
    CHECK(!parseChoiceText("yes", kSwitch)); // on/off words only when asked for
}
