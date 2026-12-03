// SPDX-License-Identifier: GPL-3.0-or-later
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <hba/core/hash.h>
#include <hba/core/note_name.h>
#include <hba/core/param_math.h>
#include <hba/core/smf.h>
#include <hba/core/wav.h>
#include <hba/dsp/allpass.h>
#include <hba/dsp/biquad.h>
#include <hba/dsp/oscillator.h>
#include <hba/dsp/pitch.h>
#include <hba/dsp/random.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <random>
#include <vector>

TEST_CASE("hba::core::Fnv1a is FNV-1a: the published offset and test vectors", "[core][hash]") {
    using hba::core::Fnv1a;
    CHECK(Fnv1a{}.value() == 0xcbf29ce484222325ull);
    CHECK(Fnv1a{}.bytes("a", 1).value() == 0xaf63dc4c8601ec8cull);
    CHECK(Fnv1a{}.bytes("foobar", 6).value() == 0x85944171f73967e8ull);
    // Values by their exact bits; text with its length, so a split moves the key.
    CHECK(Fnv1a{}.add(0.0f).value() != Fnv1a{}.add(-0.0f).value());
    CHECK(Fnv1a{}.add(1.0f).value() != Fnv1a{}.add(1.0).value());
    CHECK(Fnv1a{}.add("ab").add("c").value() != Fnv1a{}.add("a").add("bc").value());
    Fnv1a key;
    key(0.5)(2)(true);
    CHECK(key.value() == Fnv1a{}.add(0.5).add(2).add(true).value());
}

TEST_CASE("hba::core::writeWavFloat writes spec-compliant IEEE float WAV with fact chunk", "[core][wav]") {
    const auto path =
        std::filesystem::temp_directory_path() / ("hba_wave_" + std::to_string(std::random_device{}()) + ".wav");
    const std::vector<float> samples{0.25f, -0.25f, 0.5f, -0.5f, 0.0f, 0.0f};
    REQUIRE(hba::core::writeWavFloat(path.string(), samples, 2, 48000));

    std::ifstream in(path, std::ios::binary);
    std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    REQUIRE(std::filesystem::remove(path));

    // 12 (RIFF) + 26 (18-byte fmt) + 12 (4-byte fact) + 8 (data hdr) + 24 (6 floats) = 82 bytes
    REQUIRE(bytes.size() == 82u);
    CHECK(std::string(bytes.data(), 4) == "RIFF");
    CHECK(std::string(bytes.data() + 8, 4) == "WAVE");
    CHECK(std::string(bytes.data() + 12, 4) == "fmt ");
    CHECK(std::string(bytes.data() + 38, 4) == "fact");
    CHECK(std::string(bytes.data() + 50, 4) == "data");
}

TEST_CASE("hba::core::encodeSmfType0 writes valid MThd/MTrk headers and sorted events", "[core][smf]") {
    std::vector<hba::core::SmfEvent> events;
    events.push_back(hba::core::SmfEvent::msg(480, 1, 0x80, 60, 0));
    events.push_back(hba::core::SmfEvent::msg(0, 0, 0x90, 60, 100));

    const auto bytes = hba::core::encodeSmfType0(std::move(events), 960, 172.0, 960);
    const std::vector<std::uint8_t> expected{
        'M',  'T',  'h',  'd',  0, 0, 0, 6,  0, 0,    0,    1, 0x03, 0xC0,       // Type 0, one track, 960 PPQ
        'M',  'T',  'r',  'k',  0, 0, 0, 21, 0, 0xFF, 0x51, 3, 0x05, 0x52, 0xA5, // 172 BPM
        0,    0x90, 60,   100,                                                   // note-on at tick 0
        0x83, 0x60, 0x80, 60,   0,                                               // note-off at tick 480
        0x83, 0x60, 0xFF, 0x2F, 0};                                              // end at tick 960
    CHECK(bytes == expected);
}

TEST_CASE("hba::core param_math and note_name handle edge values cleanly", "[core][param]") {
    const float nanF = std::numeric_limits<float>::quiet_NaN();
    CHECK(hba::core::clampParam(nanF, 0.0f, 10.0f, 3.0f, true) == Catch::Approx(3.0f));
    CHECK(hba::core::clampParam(2.6f, 0.0f, 5.0f, 0.0f, false) == Catch::Approx(3.0f));

    const float logNorm = hba::core::toNormalisedLogSkew(200.0f, 20.0f, 2000.0f, 200.0f, 0.0f, true);
    CHECK(logNorm == Catch::Approx(0.5f).margin(1e-5f));
    CHECK(hba::core::fromNormalisedLogSkew(0.5f, 20.0f, 2000.0f, 200.0f, 0.0f, true) ==
          Catch::Approx(200.0f).margin(1e-3f));

    CHECK(hba::core::midiNoteName(69) == "A4");
    CHECK(hba::core::midiNoteName(61, false) == "C#4");
    CHECK(hba::core::midiNoteName(61, true) == "Db4");
    CHECK(hba::core::hzToNoteName(440.0f) == "A4");
}

TEST_CASE("hba::dsp pitch, random, oscillator, allpass, and biquad are accurate and finite", "[dsp]") {
    CHECK(hba::dsp::midiToHz(69.0) == Catch::Approx(440.0));
    CHECK(hba::dsp::hzToMidi(440.0) == Catch::Approx(69.0));

    hba::dsp::Lcg32 lcg(42u);
    hba::dsp::XorShift32 xs(0u);
    for (int i = 0; i < 64; ++i) {
        const double a = lcg.nextBipolar();
        const double b = xs.nextBipolar();
        CHECK(a >= -1.0);
        CHECK(a <= 1.0);
        CHECK(b >= -1.0);
        CHECK(b <= 1.0);
    }

    // AllpassPair preserves unit energy on a sine wave
    hba::dsp::AllpassPair ap;
    ap.setFreq(600.0, 48000.0);
    double inE = 0.0, outE = 0.0;
    for (int i = 0; i < 2048; ++i) {
        const double s = std::sin(hba::dsp::kTwoPi * 440.0 * i / 48000.0);
        const double y = ap.process(s);
        if (i >= 512) {
            inE += s * s;
            outE += y * y;
        }
    }
    CHECK(outE / inE == Catch::Approx(1.0).margin(0.01));

    // Biquad lowpass attenuates high frequency and passes DC at unity
    const auto lp = hba::dsp::BiquadCoefs::lowpass(500.0, 0.7071, 48000.0);
    hba::dsp::BiquadState st;
    double dc = 0.0;
    for (int i = 0; i < 2048; ++i)
        dc = st.process(lp, 1.0);
    CHECK(dc == Catch::Approx(1.0).margin(1e-4));

    // PolyBLEP saw stays bounded
    double ph = 0.0;
    const double inc = 440.0 / 48000.0;
    for (int i = 0; i < 512; ++i) {
        const double y = hba::dsp::polyBlepSaw(ph, inc);
        CHECK(std::isfinite(y));
        CHECK(std::abs(y) <= 1.15);
        ph = hba::dsp::frac(ph + inc);
    }
}

namespace {
// A PCM or extensible WAV file's bytes: a "fmt " chunk of `fmtSize` bytes, then "data".
std::vector<unsigned char> pcmWav(std::uint16_t format, std::uint16_t channels, std::uint16_t bits,
                                  const std::vector<unsigned char>& data, bool extensible = false) {
    std::vector<unsigned char> out;
    const auto le = [&out](std::uint32_t v, int n) {
        for (int i = 0; i < n; ++i)
            out.push_back(static_cast<unsigned char>((v >> (8 * i)) & 0xFFu));
    };
    const std::uint32_t fmtSize = extensible ? 40u : 16u;
    out.insert(out.end(), {'R', 'I', 'F', 'F'});
    le(4u + 8u + fmtSize + 8u + static_cast<std::uint32_t>(data.size()), 4);
    out.insert(out.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
    le(fmtSize, 4);
    le(extensible ? 0xFFFEu : format, 2);
    le(channels, 2);
    le(44100u, 4);
    le(44100u * channels * bits / 8u, 4);
    le(static_cast<std::uint32_t>(channels * bits / 8u), 2);
    le(bits, 2);
    if (extensible) {
        le(22u, 2);    // cbSize
        le(bits, 2);   // valid bits
        le(0u, 4);     // channel mask
        le(format, 2); // the sub-format GUID begins with the format code
        out.insert(out.end(), std::size_t{14}, static_cast<unsigned char>(0));
    }
    out.insert(out.end(), {'d', 'a', 't', 'a'});
    le(static_cast<std::uint32_t>(data.size()), 4);
    out.insert(out.end(), data.begin(), data.end());
    return out;
}

std::filesystem::path writeBytes(const std::vector<unsigned char>& bytes) {
    const auto path =
        std::filesystem::temp_directory_path() / ("hba_wave_" + std::to_string(std::random_device{}()) + ".wav");
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return path;
}
} // namespace

TEST_CASE("hba::core::readWav reads what the tools take in", "[core][wav]") {
    SECTION("the studio's own float files") {
        const auto path =
            std::filesystem::temp_directory_path() / ("hba_wave_" + std::to_string(std::random_device{}()) + ".wav");
        const std::vector<float> samples{0.25f, -0.25f, 0.5f, -0.5f, 0.0f, 1.0f};
        REQUIRE(hba::core::writeWavFloat(path.string(), samples, 2, 48000));
        const auto wav = hba::core::readWav(path.string());
        std::filesystem::remove(path);
        REQUIRE(wav.has_value());
        CHECK(wav->channels == 2);
        CHECK(wav->sampleRate == 48000);
        CHECK(wav->interleaved == samples);
    }
    SECTION("16- and 24-bit PCM, plain or extensible") {
        for (const bool extensible : {false, true}) {
            const auto pcm16 = writeBytes(pcmWav(1, 1, 16, {0x00, 0x40, 0x00, 0x80}, extensible));
            const auto a = hba::core::readWav(pcm16.string());
            std::filesystem::remove(pcm16);
            REQUIRE(a.has_value());
            CHECK(a->sampleRate == 44100);
            CHECK(a->interleaved == std::vector<float>{0.5f, -1.0f});
            const auto pcm24 = writeBytes(pcmWav(1, 2, 24, {0x00, 0x00, 0xC0, 0x00, 0x00, 0x20, 0xFF}, extensible));
            const auto b = hba::core::readWav(pcm24.string());
            std::filesystem::remove(pcm24);
            REQUIRE(b.has_value());
            CHECK(b->channels == 2);
            CHECK(b->interleaved == std::vector<float>{-0.5f, 0.25f}); // the odd byte left over is not a frame
        }
    }
    SECTION("nothing it cannot read") {
        CHECK_FALSE(hba::core::readWav("/nonexistent/hba.wav").has_value());
        const auto pcm8 = writeBytes(pcmWav(1, 1, 8, {0x80, 0x80}));
        CHECK_FALSE(hba::core::readWav(pcm8.string()).has_value());
        std::filesystem::remove(pcm8);
        auto noFmt = pcmWav(1, 1, 16, {0x00, 0x40});
        std::memcpy(noFmt.data() + 12, "junk", 4); // the "fmt " chunk skipped as unknown
        const auto junk = writeBytes(noFmt);
        CHECK_FALSE(hba::core::readWav(junk.string()).has_value());
        std::filesystem::remove(junk);
    }
}

#if defined(__linux__)
TEST_CASE("A buffered WAV write reports a full destination", "[core][wav]") {
    const float samples[] = {0.25f, -0.25f};
    REQUIRE_FALSE(hba::core::writeWavFloat("/dev/full", samples, 2, 48000));
}
#endif
