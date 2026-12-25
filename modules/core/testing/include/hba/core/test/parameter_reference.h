// SPDX-License-Identifier: GPL-3.0-or-later
// The tests every product runs over its parameter table: its manual's reference (hba/core/param_reference.h), its
// value text through a host's float round trip, its sentences (hba/core/param_help.h), and the numbers in its factory
// presets. A product's test file fills a ParameterTable and names it in HBA_PARAMETER_REFERENCE_TESTS. No plug-in
// ships it.
#pragma once

#include <hba/core/param_help.h>
#include <hba/core/param_reference.h>
#include <hba/core/test/environment.h>

#include <catch2/catch_test_macros.hpp>

#include <nlohmann/json.hpp>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hba::core::test {

// Set to write the file instead of comparing it.
inline constexpr const char* kWriteParameterReference = "HBA_WRITE_PARAMETER_REFERENCE";

inline std::string withoutCarriageReturns(std::string text) {
    std::erase(text, '\r');
    return text;
}

// What is wrong with the reference at `path` against `json`, the one the table generates: empty when they match.
// With HBA_WRITE_PARAMETER_REFERENCE set it writes `json` there instead. Line endings are not compared, so a
// checkout that writes CR LF still matches.
inline std::string checkParameterReference(const std::string& path, std::string_view slug, const std::string& json) {
    if (environment(kWriteParameterReference)) {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file << json;
        return file ? std::string() : "could not write " + path;
    }
    std::ifstream file(path, std::ios::binary);
    const std::string onDisk((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (file.bad() || (!file && !file.eof()) || onDisk.empty() || withoutCarriageReturns(onDisk) != json) {
        return "products/" + std::string(slug) +
               "/docs/parameters.json, which the website's manual lists, is not what the parameter table "
               "generates. Regenerate it: run `python3 factory/manuals/parameters.py " +
               std::string(slug) + "`, or from products/" + std::string(slug) + " after building, `" +
               kWriteParameterReference + "=1 ctest --preset engine -R \"parameter reference\"`. Then commit it.";
    }
    return {};
}

template <typename Spec> struct ParameterTable {
    std::string_view slug;
    // products/<slug>/docs/parameters.json, which the website's manual lists.
    std::string reference;
    std::span<const Spec> specs;
    std::span<const ParamHelp> help;
    std::string (*format)(const Spec&, float);
    std::optional<float> (*parse)(const Spec&, std::string_view);
    float (*toNormalised)(const Spec&, float);
    float (*fromNormalised)(const Spec&, float);
    // The station or page the editor shows the parameter on.
    std::string (*section)(const Spec&, std::size_t);
};

template <typename Spec> void checkReference(const ParameterTable<Spec>& table) {
    const std::string json =
        parameterReferenceJson(table.slug, table.specs, table.format, table.section,
                               [&table](const Spec& spec) { return describe(table.help, spec.key); });
    const std::string problem = checkParameterReference(table.reference, table.slug, json);
    INFO(problem);
    CHECK(problem.empty());
}

template <typename Spec> void checkRoundTripText(const ParameterTable<Spec>& table) {
    for (const auto& problem :
         roundTripTextProblems(table.specs, table.toNormalised, table.fromNormalised, table.format,
                               [&table](const Spec& spec, const std::string& text) { return table.parse(spec, text); }))
        FAIL_CHECK(problem);
}

template <typename Spec> void checkHelp(const ParameterTable<Spec>& table) {
    for (const auto& problem : helpProblems(table.specs, table.help))
        FAIL_CHECK("param_help.h: " << problem);
}

// Each number in `folder`'s presets that its parameter cannot hold. It loads clamped, so the file says one thing and
// the plug-in plays another. A choice's index is factory/quality/test_repo_rules.py's to check.
template <typename Spec>
std::vector<std::string> presetRangeProblems(std::span<const Spec> specs, const std::filesystem::path& folder) {
    using Kind = std::remove_cvref_t<decltype(Spec::kind)>;
    std::vector<std::string> problems;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        if (entry.path().extension() != ".json")
            continue;
        const auto file = entry.path().filename().string();
        std::ifstream stream(entry.path(), std::ios::binary);
        const auto preset = nlohmann::json::parse(stream, nullptr, false);
        if (!preset.is_object()) {
            problems.push_back(file + " is not a preset");
            continue;
        }
        const auto params = preset.find("params");
        const auto& values = params == preset.end() ? preset : *params;
        for (const Spec& spec : specs) {
            const auto found = values.find(std::string(spec.key));
            if (spec.kind == Kind::toggle || spec.kind == Kind::choice || found == values.end() || !found->is_number())
                continue;
            const auto value = found->template get<float>();
            if (value < spec.min || value > spec.max)
                problems.push_back(file + ": " + std::string(spec.key) + " is " + found->dump() + " and plays at " +
                                   nlohmann::json(value < spec.min ? spec.min : spec.max).dump());
        }
    }
    return problems;
}

template <typename Spec> void checkPresetRanges(const ParameterTable<Spec>& table) {
    const auto product = std::filesystem::path(table.reference).parent_path().parent_path();
    for (const auto& problem : presetRangeProblems(table.specs, product / "presets"))
        FAIL_CHECK("products/" << table.slug << "/presets/" << problem
                               << ". Write the value that plays, in the script that builds the preset too.");
}

} // namespace hba::core::test

// The four tests, named as factory/manuals/parameters.py runs the first ("parameter reference").
#define HBA_PARAMETER_REFERENCE_TESTS(table)                                                                           \
    TEST_CASE("The parameter reference matches the table", "[reference]") { hba::core::test::checkReference(table); }  \
    TEST_CASE("A host's float round trip leaves every parameter's text as it was", "[reference]") {                    \
        hba::core::test::checkRoundTripText(table);                                                                    \
    }                                                                                                                  \
    TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {                  \
        hba::core::test::checkHelp(table);                                                                             \
    }                                                                                                                  \
    TEST_CASE("Every factory preset's numbers lie in their parameters' ranges", "[reference]") {                       \
        hba::core::test::checkPresetRanges(table);                                                                     \
    }
