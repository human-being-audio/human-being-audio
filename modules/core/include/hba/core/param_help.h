// SPDX-License-Identifier: GPL-3.0-or-later
// What each parameter does to the sound, in one short sentence: the editor's hover text, a screen reader's
// description of the control, and the manual's (products/<slug>/docs/parameters.json, through
// param_reference.h). A product keeps the sentences beside its parameter table, keyed by a parameter's key, or by a
// numbered family's key with its first number written {n} ("mod{n}Rate" describes mod1Rate to mod4Rate), as the
// website's manual keys them.
#pragma once

#include <cctype>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hba::core {

struct ParamHelp {
    std::string_view key;
    std::string_view text;
};

// "mod3Rate" is "mod{n}Rate"; a key with no digits is its own family.
inline std::string familyKey(std::string_view key) {
    std::string out(key);
    const auto digit = [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; };
    std::size_t start = 0;
    while (start < out.size() && !digit(out[start]))
        ++start;
    if (start == out.size())
        return out;
    std::size_t end = start;
    while (end < out.size() && digit(out[end]))
        ++end;
    return out.replace(start, end - start, "{n}");
}

// The sentence for a parameter: its own, else its family's; empty when there is none.
inline std::string_view describe(std::span<const ParamHelp> help, std::string_view key) {
    for (const auto& entry : help)
        if (entry.key == key)
            return entry.text;
    const std::string family = familyKey(key);
    for (const auto& entry : help)
        if (entry.key == family)
            return entry.text;
    return {};
}

// What is wrong with a product's sentences against its table (whose specs each have a key): a key given twice, a
// key that describes no parameter, an empty sentence. Empty when nothing is.
template <typename Specs> std::vector<std::string> helpProblems(const Specs& specs, std::span<const ParamHelp> help) {
    std::vector<std::string> problems;
    for (std::size_t i = 0; i < help.size(); ++i) {
        const auto& entry = help[i];
        for (std::size_t j = 0; j < i; ++j)
            if (help[j].key == entry.key)
                problems.push_back("\"" + std::string(entry.key) + "\" is described twice");
        if (entry.text.empty())
            problems.push_back("\"" + std::string(entry.key) + "\" has an empty sentence");
        bool used = false;
        for (const auto& spec : specs)
            used = used || spec.key == entry.key || familyKey(spec.key) == entry.key;
        if (!used)
            problems.push_back("\"" + std::string(entry.key) + "\" describes no parameter in the table");
    }
    return problems;
}

} // namespace hba::core
