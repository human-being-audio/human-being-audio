// SPDX-License-Identifier: GPL-3.0-or-later
// The tests every product runs over its parameter table: its manual's reference (hba/core/param_reference.h), its
// value text through a host's float round trip, and its sentences (hba/core/param_help.h). A product's test file
// fills a ParameterTable and names it in HBA_PARAMETER_REFERENCE_TESTS. No plug-in ships it.
#pragma once

#include <hba/core/param_help.h>
#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace hba::core::test {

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

} // namespace hba::core::test

// The three tests, named as factory/manuals/parameters.py runs the first ("parameter reference").
#define HBA_PARAMETER_REFERENCE_TESTS(table)                                                                           \
    TEST_CASE("The parameter reference matches the table", "[reference]") { hba::core::test::checkReference(table); }  \
    TEST_CASE("A host's float round trip leaves every parameter's text as it was", "[reference]") {                    \
        hba::core::test::checkRoundTripText(table);                                                                    \
    }                                                                                                                  \
    TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {                  \
        hba::core::test::checkHelp(table);                                                                             \
    }
