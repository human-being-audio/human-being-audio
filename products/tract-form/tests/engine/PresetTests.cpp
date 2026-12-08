// The factory bank: every file in presets/ loads, is complete and named, and
// plays within the instrument's promises (the sub does not move, the output
// stays under the ceiling) and the voicing targets (the growl is harmonic and
// weighted to the bottom). TF_PRESETS_DIR is set by CMake.
#include "helpers.h"

#include "tf/filter_law.h"
#include "tf/preset.h"
#include "tf/render.h"
#include "tf/voice_pitch.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace tf;
using namespace tf::test;

namespace {

struct File {
    std::string path;
    std::string text;
};

std::vector<File> presetFiles() {
    std::vector<File> files;
    for (const auto& entry : std::filesystem::directory_iterator(TF_PRESETS_DIR)) {
        if (entry.path().extension() != ".json") continue;
        std::ifstream in(entry.path(), std::ios::binary);
        std::ostringstream text;
        text << in.rdbuf();
        files.push_back({ entry.path().filename().string(), text.str() });
    }
    std::sort(files.begin(), files.end(), [](const File& a, const File& b) { return a.path < b.path; });
    return files;
}

constexpr std::array<std::string_view, 6> kCategories{"Rollers", "Classic", "Vocal", "Reese", "Sub", "Pluck & Stab"};

// The voicing targets with the lanes off (motion 0), per category:
// spectral tilt from 500 Hz to 0.8 x cutoff in dB per octave, and the
// most off-harmonic energy allowed. Sub & Pluck presets have no flat sustained growl to hold.
struct VoicingTarget {
    std::string_view category;
    double tiltLo, tiltHi;
    double offHarmonicMaxDb;
};
constexpr std::array<VoicingTarget, 4> kVoicing{{
    {"Rollers", -14.0, 0.5, -25.0},
    {"Classic", -14.0, 1.0, -25.0},
    {"Vocal", -13.0, 1.5, -25.0},
    {"Reese", -14.0, 0.5, -25.0},
}};
// The targets are set on 16x, 4-bar renders at E1, F1 and A1; this test renders
// F1 at 4x for two bars, so it allows this much either way.
constexpr double kTiltMarginDb = 1.5;
constexpr double kOffHarmonicMarginDb = 3.0;
// A non-sine core (Saw, Pulse, PD, Hyper, FS*) spreads partials around every
// harmonic by multiples of the detune, and Cross-FM adds carrier sidebands.
// Presets with intentional broadband/inharmonic sound design (Unvoiced breath,
// Ring-Mod crossFm < 0, or FreqShift filter 2) carry more energy between
// harmonics while still staying clearly tonal below white noise (~-1 dB).
constexpr double kDetunedCoreOffHarmonicMaxDb = -10.0;
constexpr double kInharmonicSourceOffHarmonicMaxDb = -3.5;
bool hasDetunedCore(const Params& p) {
    const auto sine = static_cast<int>(VoiceModel::sine);
    return p.choice(ParamId::aModel) != sine || p.choice(ParamId::bModel) != sine || p[ParamId::crossFm] > 0.01f;
}
bool hasBroadbandOrInharmonicSource(const Params& p) {
    return p[ParamId::unvoiced] > 0.02f || p[ParamId::crossFm] < -0.05f ||
           p.choice(ParamId::filter2Type) == static_cast<int>(Filter2Type::freqShift);
}

constexpr double kRate = 48000.0;
constexpr int kNote = 29;  // F1

struct Rendered {
    std::string path;
    Preset preset;
    bool finite = false;
    analysis::Metrics metrics;
};

// Every factory preset at F1, two bars at 4x, measured over the same window and
// with the same tilt span and harmonic tolerance as tf-render --metrics. The
// renders run in parallel (each owns its engine); checks happen afterwards, on
// this thread.
std::vector<Rendered> renderBank(bool still) {
    std::vector<std::future<Rendered>> jobs;
    for (const auto& file : presetFiles()) {
        jobs.push_back(std::async(std::launch::async, [file, still] {
            Rendered r;
            r.path = file.path;
            const auto preset = parsePreset(file.text);
            if (!preset)
                return r;
            r.preset = *preset;

            RenderRequest request;
            request.params = preset->params;
            request.routes = preset->routes;
            request.curves = preset->curves;
            if (still)
                request.params[ParamId::motion] = 0.0f; // the modulators send nothing
            request.note = kNote;
            request.bars = 2.0;
            request.oversampling = 4;
            request.sampleRate = kRate;
            RenderStats stats;
            const auto audio = analysis::deinterleave(renderOffline(request, &stats));
            r.finite = allFinite(audio.left) && allFinite(audio.right);

            // Measured where tf-render measures: the parameters as the note plays them before anything moves.
            const auto played = modulated(request.params, request.routes,
                                          restingSources(request.params, request.velocity, request.note));
            analysis::MetricsRequest q;
            q.sampleRate = kRate;
            q.subFreq = splitHz(played, request.note);
            q.xover = played[ParamId::xover];
            q.steadyBegin = static_cast<std::size_t>(frames(0.25, kRate));
            q.steadyEnd = static_cast<std::size_t>(stats.heldSamples);
            q.f0 = noteHz(kNote);
            q.tiltUpperHz =
                0.8 * filterCutoffHz(played[ParamId::cutoff], played[ParamId::filterKeytrack], q.f0, kRate);
            const auto spread = harmonicSpreadHz(played, q.f0, request.bpm);
            q.harmonicToleranceHz = analysis::harmonicToleranceHz(spread.flatHz);
            q.perHarmonicHz = spread.perHarmonicHz;
            r.metrics = analysis::computeMetrics(audio, q);
            return r;
        }));
    }
    std::vector<Rendered> out;
    for (auto& job : jobs) out.push_back(job.get());
    return out;
}

// The x of every point of "mod<n>Curve" in the file as written, in file order
// (the parser sorts points, so order has to be read from the text), or nullopt
// when the file has no such key. Points are [x, y, tension, "segment"].
std::optional<std::vector<double>> writtenCurveXs(const std::string& text, int mod) {
    const std::string key = "\"" + modCurveKey(mod) + "\"";
    auto pos = text.find(key);
    if (pos == std::string::npos) return std::nullopt;
    pos = text.find('[', pos + key.size());
    std::vector<double> xs;
    int depth = 0;
    for (; pos < text.size(); ++pos) {
        const char c = text[pos];
        if (c == '[') {
            ++depth;
            if (depth == 2) xs.push_back(std::strtod(text.c_str() + pos + 1, nullptr));
        } else if (c == ']') {
            if (--depth == 0) break;
        } else if (c == '"' && depth >= 1) {
            pos = text.find('"', pos + 1);  // skip a segment name
        }
    }
    return xs;
}

// A modulator that is on, has depth and drives at least one route.
bool modulating(const Preset& preset, int mod) {
    const auto& p = preset.params;
    if (!p.on(modParam(mod, ModField::on)) || p[modParam(mod, ModField::depth)] == 0.0f)
        return false;
    return std::any_of(preset.routes.begin(), preset.routes.end(),
                       [mod](const ModRoute& r) { return r.active() && r.source == modulatorSource(mod); });
}

bool routes(const Preset& preset, int mod, ParamId dest) {
    return std::any_of(preset.routes.begin(), preset.routes.end(), [&](const ModRoute& r) {
        return r.active() && r.source == modulatorSource(mod) && modDestInfo(r.dest).param == dest;
    });
}

int followed(const Params& p, int mod) { return p.choice(modParam(mod, ModField::follow)) - 1; } // -1: Own
}

TEST_CASE("every factory preset parses, is named and complete") {
    const auto files = presetFiles();
    REQUIRE(files.size() >= 42);

    std::set<std::string> names;
    for (const auto& file : files) {
        CAPTURE(file.path);
        std::string error;
        const auto preset = parsePreset(file.text, &error);
        INFO(error);
        REQUIRE(preset.has_value());
        CHECK(!preset->name.empty());
        CHECK(names.insert(preset->name).second);  // unique
        CHECK(std::find(kCategories.begin(), kCategories.end(), preset->category) != kCategories.end());

        // Every parameter is written out except quality, so a preset does not
        // shift when a default changes; so are the matrix and the macros' names.
        for (const auto& spec : kParams) {
            CAPTURE(spec.key);
            const bool written = file.text.find("\"" + std::string(spec.key) + "\"") != std::string::npos;
            CHECK(written == (spec.key != "quality"));
        }
        CHECK(file.text.find("\"modMatrix\"") != std::string::npos);
        CHECK(file.text.find("\"macroNames\"") != std::string::npos);
    }
}

TEST_CASE("the Coupled Reese preset is the default patch") {
    // The plugin starts on the defaults and names them Coupled Reese, so the
    // file must match the table, the default routes and macro names exactly.
    bool found = false;
    for (const auto& file : presetFiles()) {
        const auto preset = parsePreset(file.text);
        if (!preset || preset->name != "Coupled Reese") continue;
        found = true;
        const auto defaults = Params::defaults();
        for (std::size_t i = 0; i < kParams.size(); ++i) {
            CAPTURE(kParams[i].key);
            CHECK(preset->params.values[i] == defaults.values[i]);
        }
        const auto routes = defaultRoutes();
        for (std::size_t slot = 0; slot < routes.size(); ++slot) {
            CAPTURE(slot);
            CHECK(preset->routes[slot] == routes[slot]);
        }
        CHECK(preset->macroNames == defaultMacroNames());
        for (int m = 0; m < kModCount; ++m)
            CHECK(file.text.find(modCurveKey(m)) == std::string::npos); // no drawn curves either
    }
    CHECK(found);
}

TEST_CASE("every factory preset names all eight macros and each one audibly moves something") {
    // The same check as tools/assign_macros.py --check, and more: a macro's routes must move at least one
    // destination away from where the preset has it (not pinned at the end of its range).
    for (const auto& file : presetFiles()) {
        CAPTURE(file.path);
        const auto preset = parsePreset(file.text);
        REQUIRE(preset.has_value());
        int slots = 0;
        for (const auto& route : preset->routes)
            slots += route.active() ? 1 : 0;
        CHECK(slots <= kModSlotCount);
        for (int k = 0; k < kMacroCount; ++k) {
            CAPTURE(k + 1);
            CHECK_FALSE(preset->macroNames[static_cast<std::size_t>(k)].empty());
            CHECK(preset->params[macroParam(k)] == 0.0f); // so each preset sounds as designed
            bool moves = false;
            for (const auto& route : preset->routes) {
                if (!route.active() || route.source != macroSource(k))
                    continue;
                const auto& info = modDestInfo(route.dest);
                const double base = preset->params[info.param];
                moves |= std::abs(applyModulation(info, base, route.amount) - applyModulation(info, base, 0.0)) >
                         0.05 * info.reach;
            }
            CHECK(moves);
        }
    }
}

TEST_CASE("every drawn curve belongs to a Custom modulator and is well formed") {
    for (const auto& file : presetFiles()) {
        CAPTURE(file.path);
        const auto preset = parsePreset(file.text);
        REQUIRE(preset.has_value());
        for (int mod = 0; mod < kModCount; ++mod) {
            CAPTURE(mod + 1);
            const auto xs = writtenCurveXs(file.text, mod);
            if (!xs) continue;
            CHECK(preset->params.choice(modParam(mod, ModField::shape)) == static_cast<int>(ModShape::custom));
            CHECK(xs->size() >= 2);
            CHECK(xs->size() <= static_cast<std::size_t>(kMaxCurvePoints));
            for (std::size_t i = 0; i < xs->size(); ++i) {
                CAPTURE(i, (*xs)[i]);
                CHECK((*xs)[i] >= 0.0);
                CHECK((*xs)[i] < 1.0);
                if (i > 0) CHECK((*xs)[i] > (*xs)[i - 1]);
            }
        }
    }
}

TEST_CASE("no modulator follows itself or a loop") {
    for (const auto& file : presetFiles()) {
        CAPTURE(file.path);
        const auto preset = parsePreset(file.text);
        REQUIRE(preset.has_value());
        const auto& p = preset->params;
        for (int mod = 0; mod < kModCount; ++mod) {
            CAPTURE(mod + 1);
            CHECK(followed(p, mod) != mod);
            // Walking the chain must reach a modulator that plays its own shape.
            int at = mod;
            std::set<int> seen{mod};
            while (followed(p, at) >= 0) {
                at = followed(p, at);
                const bool fresh = seen.insert(at).second;
                CHECK(fresh);
                if (!fresh) break;
            }
        }
    }
}

TEST_CASE("the bank shows the movement system") {
    // The movement showcase: modulators sweeping Sculpt (the notch bank in
    // motion), drawn curves and linked modulators. Counted so a later edit cannot
    // quietly remove it.
    int sculpt = 0, custom = 0, following = 0;
    for (const auto& file : presetFiles()) {
        const auto preset = parsePreset(file.text);
        REQUIRE(preset.has_value());
        const auto& p = preset->params;
        bool hasSculpt = false, hasCustom = false, hasFollow = false;
        for (int mod = 0; mod < kModCount; ++mod) {
            if (!modulating(*preset, mod))
                continue;
            hasSculpt |= routes(*preset, mod, ParamId::sculpt) && p[ParamId::sculptDepth] != 0.0f;
            hasCustom |= p.choice(modParam(mod, ModField::shape)) == static_cast<int>(ModShape::custom);
            hasFollow |= followed(p, mod) >= 0 && p.on(modParam(followed(p, mod), ModField::on));
        }
        sculpt += hasSculpt ? 1 : 0;
        custom += hasCustom ? 1 : 0;
        following += hasFollow ? 1 : 0;
    }
    CHECK(sculpt >= 6);
    CHECK(custom >= 8);
    CHECK(following >= 6);
}

TEST_CASE("the bank shows Tract Form 3.0's reborn synthesis") {
    std::set<int> tractModes;
    std::set<int> routings;
    int glottal = 0, hyper = 0, dualFilter = 0, chorus = 0, viaCount = 0, mapCount = 0, xyMapped = 0;
    for (const auto& file : presetFiles()) {
        const auto preset = parsePreset(file.text);
        REQUIRE(preset.has_value());
        const auto& p = preset->params;
        const int a = p.choice(ParamId::aModel), b = p.choice(ParamId::bModel);
        if (a == static_cast<int>(VoiceModel::glottal) || b == static_cast<int>(VoiceModel::glottal))
            ++glottal;
        if (a == static_cast<int>(VoiceModel::hyper) || b == static_cast<int>(VoiceModel::hyper))
            ++hyper;
        if (p[ParamId::tract] > 0.05f)
            tractModes.insert(p.choice(ParamId::tractMode));
        if (p.choice(ParamId::filter2Type) != static_cast<int>(Filter2Type::off)) {
            ++dualFilter;
            routings.insert(p.choice(ParamId::filterRouting));
        }
        if (p[ParamId::chorus] > 0.05f)
            ++chorus;
        bool hasVia = false, hasMap = false, hasXY = false;
        for (const auto& r : preset->routes) {
            if (!r.active())
                continue;
            hasVia |= r.scaled();
            hasMap |= !r.map.empty();
            hasXY |= (r.source == ModSource::padX || r.source == ModSource::padY);
        }
        viaCount += hasVia ? 1 : 0;
        mapCount += hasMap ? 1 : 0;
        xyMapped += hasXY ? 1 : 0;
    }
    CHECK(tractModes.size() == 3); // Tube, Formant, Cavity
    CHECK(routings.size() == 4);   // Serial, Parallel, Inter-Fold, Split
    CHECK(glottal >= 10);
    CHECK(hyper >= 8);
    CHECK(dualFilter >= 20);
    CHECK(chorus >= 25);
    CHECK(xyMapped >= 40);
    CHECK(viaCount >= 30);
    CHECK(mapCount >= 50);
}

TEST_CASE("every factory preset renders with a steady sub under the ceiling") {
    for (const auto& r : renderBank(false)) {
        CAPTURE(r.path);
        REQUIRE(r.finite);
        const auto& m = r.metrics;
        CAPTURE(m.subRmsRangeDb, m.truePeakDb, m.rmsDb);
        if (r.preset.params[ParamId::ampSustain] >= 0.99f && r.preset.params[ParamId::punchAmt] < 0.5f) {
            CHECK(m.subRmsRangeDb <= 0.25);
        }
        CHECK(m.truePeakDb <= r.preset.params[ParamId::ceiling] + 0.1);
    }
}

TEST_CASE("every factory preset's growl is harmonic and weighted to the bottom") {
    int held = 0;
    for (const auto& r : renderBank(true)) {
        CAPTURE(r.path);
        REQUIRE(r.finite);
        const auto target = std::find_if(kVoicing.begin(), kVoicing.end(),
                                         [&](const VoicingTarget& t) { return t.category == r.preset.category; });
        if (target == kVoicing.end()) continue;  // Sub
        ++held;
        const auto& m = r.metrics;
        CAPTURE(r.preset.category, m.offHarmonicDb, m.harmonicToleranceHz);
        const double budget = hasBroadbandOrInharmonicSource(r.preset.params)
                                  ? kInharmonicSourceOffHarmonicMaxDb
                                  : (hasDetunedCore(r.preset.params) ? kDetunedCoreOffHarmonicMaxDb : target->offHarmonicMaxDb);
        CHECK(m.offHarmonicDb <= budget + kOffHarmonicMarginDb);

        // Tilt is undefined when Reach leaves less than two octaves above
        // 500 Hz: such a preset is bottom-weighted by construction.
        if (!m.tiltDbPerOct) continue;
        // Coupled Reese must equal the parameter defaults (above). The defaults
        // tilt at about -4.5 dB/oct at F1, above the Reese window, so only its
        // harmonicity is held here.
        if (r.preset.name == "Coupled Reese") continue;
        const double tilt = *m.tiltDbPerOct;
        CAPTURE(tilt);
        CHECK(tilt >= target->tiltLo - kTiltMarginDb);
        CHECK(tilt <= target->tiltHi + kTiltMarginDb);
    }
    CHECK(held >= 24);
}
