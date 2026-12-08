#include "tf/param_help.h"
#include "tf/params.h"

#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <initializer_list>
#include <string>
#include <string_view>

namespace {

struct Section {
    std::string_view name;
    std::initializer_list<std::string_view> keys;
};

// The station or page each parameter is on (ui/src/stage.cpp, ui/src/deck.cpp); the voicing is the kit's
// section on the Play page, and the modulators each have a page of their own.
const std::array<Section, 10> kSections{{
    {"Macros", {"macro1", "macro2", "macro3", "macro4", "macro5", "macro6", "macro7", "macro8"}},
    {"Play",
     {"beat",       "beatLock",   "glide",       "glideCurve", "punchAmt",  "punchMs",     "ampAttack",   "ampDecay",
      "ampSustain", "ampRelease", "ampVelocity", "fEnvAttack", "fEnvDecay", "fEnvSustain", "fEnvRelease", "fEnvCutoff",
      "fEnvTract",  "fEnvVel",    "playMode",    "glideMode",  "bendRange", "octave",      "quality"}},
    {"Voices", {"coupling",   "phaseReset", "aDetune", "bDetune",    "aRatio",  "bRatio", "aPhase",
                "bPhase",     "aPm",        "bPm",     "aModel",     "bModel",  "aShape", "bShape",
                "oscBalance", "stack",      "spread",  "reeseCross", "crossFm", "drift"}},
    {"Tract",
     {"tract", "tractMode", "vowelA", "vowelB", "morphX", "morphY", "tractShift", "tractQ", "unvoiced", "tractPos"}},
    {"Fold", {"warp", "fbTime", "fbAmount", "foldType", "drive", "asym", "weight"}},
    {"Filter",
     {"cutoff", "filterKeytrack", "filterType", "filterRes", "filterDrive", "filterPos", "filterRouting", "filter2Type",
      "filter2Cutoff", "filter2Res", "filterMix"}},
    {"Sculpt",
     {"sculpt", "sculptDepth", "sculptCount", "sculptSpread", "sculptRes", "sculptMode", "chorus", "chorusRate",
      "air"}},
    {"Sub", {"subSplit", "fit", "subWarmth", "subLevel", "subOctave", "subFuse", "growlLevel"}},
    {"Output", {"width", "midGain", "sideGain", "xover", "squash", "limit", "ceiling"}},
    {"Matrix", {"motion"}},
}};

std::string sectionOf(const tf::ParamSpec& spec, std::size_t index) {
    const auto first = static_cast<std::size_t>(tf::ParamId::mod1On);
    if (index >= first && index < first + static_cast<std::size_t>(tf::kModCount * tf::kModFieldCount))
        return "Mod " + std::to_string(1 + (index - first) / static_cast<std::size_t>(tf::kModFieldCount));
    for (const auto& section : kSections)
        for (const auto key : section.keys)
            if (key == spec.key)
                return std::string(section.name);
    return {};
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "tract-form", tf::kParams, [](const tf::ParamSpec& spec, float value) { return tf::formatValue(spec, value); },
        sectionOf, [](const tf::ParamSpec& spec) { return hba::core::describe(tf::kParamHelp, spec.key); });
    const std::string problem = hba::core::checkParameterReference(TF_PARAMETER_REFERENCE, "tract-form", json);
    INFO(problem);
    CHECK(problem.empty());
}

TEST_CASE("A host's float round trip leaves every parameter's text as it was", "[reference]") {
    for (const auto& problem : hba::core::roundTripTextProblems(
             tf::kParams, [](const tf::ParamSpec& s, float v) { return tf::toNormalised(s, v); },
             [](const tf::ParamSpec& s, float n) { return tf::fromNormalised(s, n); },
             [](const tf::ParamSpec& s, float v) { return tf::formatValue(s, v); },
             [](const tf::ParamSpec& s, const std::string& text) { return tf::parseValueText(s, text); }))
        FAIL_CHECK(problem);
}

TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {
    for (const auto& problem : hba::core::helpProblems(tf::kParams, tf::kParamHelp))
        FAIL_CHECK("tf/param_help.h: " << problem);
}
