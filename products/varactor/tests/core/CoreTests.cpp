// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "vr/dsp_law.h"
#include "vr/modulation.h"
#include "vr/param_help.h"
#include "vr/params.h"
#include "vr/preset.h"
#include "vr/sequencer.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <string>
#include <vector>

namespace {

// A one-track file's notes in order: "120+48" starts note 48 at tick 120, "186-48" ends it.
std::string notesOf(const std::vector<std::uint8_t>& smf) {
    std::string notes;
    std::uint32_t tick = 0;
    for (std::size_t pos = 22; pos < smf.size();) { // past the file's header and the track's
        std::uint32_t delta = 0;
        do
            delta = (delta << 7u) | (smf[pos] & 0x7Fu);
        while ((smf[pos++] & 0x80u) != 0u);
        tick += delta;
        if (smf[pos] == 0xFFu) {
            pos += 3u + smf[pos + 2];
            continue;
        }
        notes += (notes.empty() ? "" : " ") + std::to_string(tick) + ((smf[pos] & 0xF0u) == 0x90u ? "+" : "-") +
                 std::to_string(smf[pos + 1]);
        pos += 3;
    }
    return notes;
}

} // namespace

TEST_CASE("Varactor parameter catalog, normalization, and formatting round-trip", "[core][params]") {
    REQUIRE(vr::kFeaturedCount == 64);
    REQUIRE(vr::kParamHelp.size() == vr::kParamCount);

    for (std::size_t i = 0; i < vr::kParamCount; ++i) {
        const auto& s = vr::kParams[i];
        REQUIRE(static_cast<std::size_t>(s.id) == i);
        REQUIRE(vr::findParam(s.key) == s.id);
        const float normDef = vr::toNormalized(s, s.def);
        REQUIRE(normDef >= 0.0f);
        REQUIRE(normDef <= 1.0f);
        const float back = vr::fromNormalized(s, normDef);
        REQUIRE(back == Catch::Approx(s.def).margin(std::max(1.0e-3f, std::abs(s.max - s.min) * 1.0e-3f)));

        const std::string text = vr::formatValue(s, s.def);
        REQUIRE(!text.empty());
        const auto parsed = vr::parseValue(s, text);
        REQUIRE(parsed.has_value());
        REQUIRE(*parsed == Catch::Approx(s.def).margin(std::max(0.05f, std::abs(s.max - s.min) * 0.01f)));
    }

    // ASCII parsing for Unicode choice labels (2x, +-12 st, octave choices, etc.)
    REQUIRE(vr::parseValue(vr::spec(vr::ParamId::quality), "4x") == Catch::Approx(2.0f));
    REQUIRE(vr::parseValue(vr::spec(vr::ParamId::bendRange), "12") == Catch::Approx(2.0f));
    REQUIRE(vr::parseValue(vr::spec(vr::ParamId::octave), "0 oct") == Catch::Approx(2.0f));
    REQUIRE(vr::parseValue(vr::spec(vr::ParamId::octave), "-2") == Catch::Approx(0.0f));
    REQUIRE(vr::parseValue(vr::spec(vr::ParamId::octave), "+1") == Catch::Approx(3.0f));

    // No duplicate choices in delayTime (includes 1/8T triplet)
    for (std::size_t i = 0; i < vr::choices::delayTime.size(); ++i) {
        for (std::size_t j = i + 1; j < vr::choices::delayTime.size(); ++j) {
            REQUIRE(vr::choices::delayTime[i] != vr::choices::delayTime[j]);
        }
    }
}

TEST_CASE("Varactor preset JSON, via-scaled matrix, and 32-step polymetric sequence round-trip", "[core][preset]") {
    vr::Preset p;
    p.name = "Five-Cell Acid";
    p.category = "Acid Seq";
    p.params[vr::ParamId::foldModel] = 2.0f;
    p.params[vr::ParamId::foldAmount] = 0.72f;
    p.params[vr::ParamId::acidCutoff] = 640.0f;
    p.params[vr::ParamId::acidRes] = 0.78f;
    p.params[vr::ParamId::seqMode] = 1.0f;
    p.params[vr::ParamId::seqPitchLen] = 13.0f;
    p.params[vr::ParamId::seqLockLen] = 7.0f;
    p.macroNames = {"Fold", "Vactrol", "Squelch", "FM", "Drive", "Accent", "Delay", "Lock"};
    p.routes[0] = vr::Matrix::route(vr::ModSource::vactrol, vr::ParamId::foldAmount, 0.45f, {}, vr::ModSource::macro1);
    p.routes[1] = vr::Matrix::route(vr::ModSource::mod1, vr::ParamId::acidCutoff, -0.35f, {}, vr::ModSource::seqAcc);
    p.sequence.steps[3].active = true;
    p.sequence.steps[3].semi = 12;
    p.sequence.steps[3].accent = true;
    p.sequence.steps[3].slide = true;
    p.sequence.steps[3].ratchet = 3;
    p.sequence.steps[3].prob = 85;
    p.sequence.steps[3].foldLock = 0.65f;
    p.sequence.steps[3].cutoffLock = -0.40f;
    p.sequence.steps[3].pingLock = 0.80f;

    const std::string json = vr::serializePreset(p);
    std::string err;
    const auto parsed = vr::parsePreset(json, &err);
    REQUIRE(parsed.has_value());
    REQUIRE(err.empty());
    REQUIRE(parsed->name == p.name);
    REQUIRE(parsed->category == p.category);
    REQUIRE(parsed->params[vr::ParamId::foldModel] == Catch::Approx(2.0f));
    REQUIRE(parsed->params[vr::ParamId::acidCutoff] == Catch::Approx(640.0f).margin(0.5f));
    REQUIRE(parsed->params[vr::ParamId::seqPitchLen] == Catch::Approx(13.0f));
    REQUIRE(parsed->params[vr::ParamId::seqLockLen] == Catch::Approx(7.0f));
    REQUIRE(parsed->routes[0].source == vr::ModSource::vactrol);
    REQUIRE(parsed->routes[0].via == vr::ModSource::macro1);
    REQUIRE(parsed->routes[0].amount == Catch::Approx(0.45f).margin(1e-3f));
    REQUIRE(parsed->routes[1].via == vr::ModSource::seqAcc);
    REQUIRE(parsed->sequence == p.sequence);

    // Session serialization helpers round-trip
    const auto seqBack = vr::parseSequence(vr::serialiseSequence(p.sequence));
    REQUIRE(seqBack == p.sequence);

    const auto routesBack = vr::parseRoutes(vr::serialiseRoutes(p.routes));
    REQUIRE(routesBack[0].source == vr::ModSource::vactrol);
    REQUIRE(routesBack[0].via == vr::ModSource::macro1);

    // SMF MIDI export produces valid MThd / MTrk header bytes and unrolls polymetric pitch x lock loops!
    const auto midi = vr::buildSeqMidiBytes(p.sequence, 16, 0, 4, 0.55f, 0.15f, 132.0, 16);
    REQUIRE(midi.size() > 32);
    REQUIRE(midi[0] == 'M');
    REQUIRE(midi[1] == 'T');
    REQUIRE(midi[2] == 'h');
    REQUIRE(midi[3] == 'd');

    const auto polyMidi = vr::buildSeqMidiBytes(p.sequence, 5, 0, 4, 0.55f, 0.25f, 132.0, 7);
    const auto shortMidi = vr::buildSeqMidiBytes(p.sequence, 5, 0, 4, 0.55f, 0.25f, 132.0, 5);
    REQUIRE(polyMidi.size() > shortMidi.size()); // lcm(5, 7) = 35 steps vs 5 steps!

    // Partial sequence JSON clears trailing steps cleanly instead of preserving stale data
    const auto partialSeq = vr::parseSequence("[{\"on\":true,\"semi\":7}]");
    REQUIRE(partialSeq.steps[0].active);
    REQUIRE(partialSeq.steps[0].semi == 7);
    REQUIRE_FALSE(partialSeq.steps[1].active);

    // Slide + Ratchet > 1 must emit non-overlapping same-pitch NoteOff before next NoteOn
    vr::SeqPattern ratchPat{};
    ratchPat.steps[0].active = true;
    ratchPat.steps[0].semi = 0;
    ratchPat.steps[0].slide = true;
    ratchPat.steps[0].ratchet = 2;
    const auto ratchMidi = vr::buildSeqMidiBytes(ratchPat, 1, 0, 4, 0.85f, 0.0f, 120.0, 1);
    REQUIRE(ratchMidi.size() > 32);
    // Walk MTrk events and verify NoteOn/NoteOff alternate cleanly without overlapping same pitch
    std::size_t pos = 0;
    while (pos + 4 < ratchMidi.size() && !(ratchMidi[pos] == 'M' && ratchMidi[pos + 1] == 'T' &&
                                           ratchMidi[pos + 2] == 'r' && ratchMidi[pos + 3] == 'k'))
        ++pos;
    REQUIRE(pos + 8 < ratchMidi.size());
    pos += 8;
    int heldCount = 0;
    int noteOns = 0;
    while (pos < ratchMidi.size()) {
        while (pos < ratchMidi.size() && (ratchMidi[pos] & 0x80u) != 0u)
            ++pos;
        if (pos >= ratchMidi.size())
            break;
        ++pos; // delta last byte
        if (pos >= ratchMidi.size())
            break;
        const std::uint8_t status = ratchMidi[pos++];
        if (status == 0xffu) {
            if (pos + 1 >= ratchMidi.size())
                break;
            ++pos; // meta type
            const std::uint8_t len = ratchMidi[pos++];
            pos += len;
        } else if ((status & 0xf0u) == 0x90u) {
            REQUIRE(heldCount == 0); // Previous ratchet sub-step must have released before next NoteOn!
            ++heldCount;
            ++noteOns;
            pos += 2;
        } else if ((status & 0xf0u) == 0x80u) {
            REQUIRE(heldCount == 1);
            --heldCount;
            pos += 2;
        } else {
            pos += 2;
        }
    }
    REQUIRE(noteOns == 2);
    REQUIRE(heldCount == 0);
}

TEST_CASE("In the dragged MIDI a slide holds one note where the pitch stays, and overlaps two where it moves",
          "[core][sequence]") {
    vr::SeqPattern pattern{};
    for (std::size_t i = 0; i < 4; ++i)
        pattern.steps[i].active = i < 2;
    pattern.steps[0].slide = true;
    const auto midi = [&] { return notesOf(vr::buildSeqMidiBytes(pattern, 4, 0, 4, 0.55f, 0.0f, 120.0)); };
    CHECK(midi() == "0+48 186-48");

    pattern.steps[1].semi = 12;
    CHECK(midi() == "0+48 120+60 130-48 186-60");

    // Through a run of them, to the end of the last.
    pattern.steps[1].semi = 0;
    pattern.steps[1].slide = pattern.steps[2].active = true;
    CHECK(midi() == "0+48 306-48");

    // From one of a step's ratchets to the next, and from its last to the first of the next one's.
    pattern.steps[1].slide = pattern.steps[2].active = false;
    pattern.steps[0].ratchet = pattern.steps[1].ratchet = 2;
    CHECK(midi() == "0+48 60-48 60+48 153-48 180+48 213-48");

    // Over a step whose chance doesn't come up, to where its gate would close; onto one that is off, not at all.
    pattern.steps[0].ratchet = pattern.steps[1].ratchet = 1;
    pattern.steps[1].prob = 0;
    CHECK(midi() == "0+48 186-48");
    pattern.steps[1].prob = 100;
    pattern.steps[1].active = false;
    CHECK(midi() == "0+48 120-48");
}

TEST_CASE("All five ADAA2 wavefolder laws have exact F2' == F1 and F1' == F0 derivatives", "[core][math]") {
    constexpr double h = 1.0e-5;
    for (int m = 0; m < static_cast<int>(vr::FoldModel::count); ++m) {
        const auto model = static_cast<vr::FoldModel>(m);
        for (int k = -45; k <= 45; ++k) {
            const double x = static_cast<double>(k) * 0.113; // Avoids exact knot corners
            const double numF0 =
                (vr::law::foldAntiderivative1(model, x + h) - vr::law::foldAntiderivative1(model, x - h)) / (2.0 * h);
            const double numF1 =
                (vr::law::foldAntiderivative2(model, x + h) - vr::law::foldAntiderivative2(model, x - h)) / (2.0 * h);
            const double f0 = vr::law::foldTransfer(model, x);
            const double f1 = vr::law::foldAntiderivative1(model, x);
            REQUIRE(numF0 == Catch::Approx(f0).margin(1.0e-4));
            REQUIRE(numF1 == Catch::Approx(f1).margin(1.0e-4));
        }
    }
}

TEST_CASE("Mod Ratio Lock snaps in log-frequency space and Vactrol cutoff blooms musically",
          "[core][math][regression]") {
    // Log-space Ratio Lock must map 0 st -> 1.0x, +7 st -> 1.5x, +12 st -> 2.0x, +19 st -> 3.0x, -12 st -> 0.5x!
    REQUIRE(vr::modFreqMultiplier(-24.0, 0.0, true) == Catch::Approx(0.25).margin(1.0e-6));
    REQUIRE(vr::modFreqMultiplier(-12.0, 0.0, true) == Catch::Approx(0.50).margin(1.0e-6));
    REQUIRE(vr::modFreqMultiplier(0.0, 0.0, true) == Catch::Approx(1.00).margin(1.0e-6));
    REQUIRE(vr::modFreqMultiplier(7.0, 0.0, true) == Catch::Approx(1.50).margin(1.0e-6));
    REQUIRE(vr::modFreqMultiplier(12.0, 0.0, true) == Catch::Approx(2.00).margin(1.0e-6));
    REQUIRE(vr::modFreqMultiplier(17.5, 0.0, true) == Catch::Approx(2.756).margin(1.0e-4));
    REQUIRE(vr::modFreqMultiplier(19.0, 0.0, true) == Catch::Approx(3.00).margin(1.0e-6));
    REQUIRE(vr::modFreqMultiplier(24.0, 0.0, true) == Catch::Approx(4.00).margin(1.0e-6));
    // Unlocked mode tracks continuous semitone + fine-cent ratio
    REQUIRE(vr::modFreqMultiplier(12.0, 100.0, false) == Catch::Approx(std::exp2(13.0 / 12.0)).margin(1.0e-6));

    // CdS Vactrol cutoff law must bloom musically above baseHz without pegging flat at 20 kHz!
    const double restHz = vr::law::vactrolCutoffHz(320.0, 0.0);
    const double midHz = vr::law::vactrolCutoffHz(320.0, 0.65);
    const double fullHz = vr::law::vactrolCutoffHz(320.0, 1.0);
    REQUIRE(restHz == Catch::Approx(320.0).margin(1.0));
    REQUIRE(midHz > 900.0);
    REQUIRE(midHz < 6500.0);
    REQUIRE(fullHz > midHz * 1.4);
    REQUIRE(fullHz < 16000.0);
}
