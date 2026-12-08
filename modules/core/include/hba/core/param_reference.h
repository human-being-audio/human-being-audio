// SPDX-License-Identifier: GPL-3.0-or-later
// A product's parameter table as the JSON its user manual on the website lists (products/<slug>/docs/
// parameters.json): every parameter's key, name, section, kind, unit, range and default, the values written by
// the product's own formatter so they read as the plug-in shows them. Each product's tests generate it from the
// table and compare it with the file, so the manual cannot drift from the code.
#pragma once

#include <hba/core/value_text.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace hba::core {

// Set to write the file instead of comparing it.
inline constexpr const char* kWriteParameterReference = "HBA_WRITE_PARAMETER_REFERENCE";

// The unit a parameter's values are shown in, as the reference names it: the studio's Unit, a unit written as
// text, or a product's own Unit enum, matched by its enumerators' names. Nothing for a unit this does not know,
// which the reference refuses rather than leave blank.
template <typename UnitT> std::optional<std::string> unitName(const UnitT& unit) {
    if constexpr (std::is_convertible_v<const UnitT&, std::string_view>) {
        return std::string(std::string_view(unit));
    } else if constexpr (std::is_same_v<UnitT, Unit>) {
        return std::string(unitSymbol(unit));
    } else {
        if constexpr (requires { UnitT::none; }) {
            if (unit == UnitT::none)
                return std::string();
        }
        if constexpr (requires { UnitT::percent; }) {
            if (unit == UnitT::percent)
                return std::string(unitSymbol(Unit::percent));
        }
        if constexpr (requires { UnitT::ms; }) {
            if (unit == UnitT::ms)
                return std::string(unitSymbol(Unit::ms));
        }
        if constexpr (requires { UnitT::hz; }) {
            if (unit == UnitT::hz)
                return std::string(unitSymbol(Unit::hz));
        }
        if constexpr (requires { UnitT::dB; }) {
            if (unit == UnitT::dB)
                return std::string(unitSymbol(Unit::dB));
        }
        if constexpr (requires { UnitT::semitones; }) {
            if (unit == UnitT::semitones)
                return std::string(unitSymbol(Unit::semitones));
        }
        if constexpr (requires { UnitT::cents; }) {
            if (unit == UnitT::cents)
                return std::string(unitSymbol(Unit::cents));
        }
        if constexpr (requires { UnitT::degrees; }) {
            if (unit == UnitT::degrees)
                return std::string(unitSymbol(Unit::degrees));
        }
        if constexpr (requires { UnitT::ratio; }) {
            if (unit == UnitT::ratio)
                return std::string(unitSymbol(Unit::ratio));
        }
        if constexpr (requires { UnitT::multiplier; }) {
            if (unit == UnitT::multiplier)
                return std::string(unitSymbol(Unit::ratio));
        }
        // A multiple of the played note's frequency.
        if constexpr (requires { UnitT::harmonic; }) {
            if (unit == UnitT::harmonic)
                return std::string("harmonic");
        }
        // A modulator's musical speed step ("×2", "÷1.5").
        if constexpr (requires { UnitT::speed; }) {
            if (unit == UnitT::speed)
                return std::string("step");
        }
        if constexpr (requires { UnitT::cycles; }) {
            if (unit == UnitT::cycles)
                return std::string("cycles");
        }
        return std::nullopt;
    }
}

// Where each parameter of a table ordered by section sits: each section starts at its first parameter's key
// and runs to the next section's. For a product whose table names no sections.
struct SectionStart {
    std::string_view key;
    std::string_view section;
};

template <typename Specs>
std::vector<std::string> sectionRuns(const Specs& specs, std::initializer_list<SectionStart> starts) {
    std::vector<std::string> sections;
    const auto* start = starts.begin();
    std::string current;
    for (const auto& spec : specs) {
        if (start != starts.end() && spec.key == start->key) {
            current = std::string(start->section);
            ++start;
        } else if (current.empty()) {
            throw std::logic_error("the first section must start at the table's first parameter, \"" +
                                   std::string(spec.key) + "\"");
        }
        sections.push_back(current);
    }
    if (start != starts.end())
        throw std::logic_error("section \"" + std::string(start->section) + "\" starts at \"" +
                               std::string(start->key) + "\", which is not in the table after the sections before it");
    return sections;
}

namespace reference_detail {

inline void quote(std::string& out, std::string_view text) {
    out.push_back('"');
    for (const char c : text) {
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (static_cast<unsigned char>(c) < 0x20u) {
                char escaped[8];
                std::snprintf(escaped, sizeof escaped, "\\u%04x", static_cast<unsigned>(c));
                out += escaped;
            } else {
                out.push_back(c);
            }
        }
    }
    out.push_back('"');
}

inline void field(std::string& out, std::string_view name, std::string_view value) {
    out += ", ";
    quote(out, name);
    out += ": ";
    quote(out, value);
}

inline std::optional<std::string> environment(const char* name) {
#if defined(_WIN32)
    char* value = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&value, &size, name) != 0 || value == nullptr)
        return std::nullopt;
    std::string out(value);
    std::free(value);
    return out;
#else
    const char* value = std::getenv(name);
    if (value == nullptr)
        return std::nullopt;
    return std::string(value);
#endif
}

inline std::string withoutCarriageReturns(std::string text) {
    std::erase(text, '\r');
    return text;
}

} // namespace reference_detail

// The reference for `specs`, a product's table (each spec has key, name, kind with toggle and choice
// enumerators, min, max, def, unit, choices and automatable, as hba::host::makeParameterLayout reads them).
// `format(spec, value)` is the product's own value text; `sectionOf(spec, index)` the page or section the
// editor shows it on; `describe(spec)` what it does to the sound (param_help.h), written when there is one. Throws
// std::logic_error naming the parameter when a section, a unit or a value's text is missing.
template <typename Specs, typename Format, typename SectionOf, typename Describe>
std::string parameterReferenceJson(std::string_view slug, const Specs& specs, Format&& format, SectionOf&& sectionOf,
                                   Describe&& describe) {
    using reference_detail::field;
    using reference_detail::quote;
    std::string out = "{\n  \"product\": ";
    quote(out, slug);
    out += ",\n  \"parameters\": [";
    std::size_t index = 0;
    for (const auto& spec : specs) {
        using Kind = std::remove_cvref_t<decltype(spec.kind)>;
        const auto fail = [&spec](const std::string& what) {
            return std::logic_error("parameter \"" + std::string(spec.key) + "\": " + what);
        };
        const std::string section(sectionOf(spec, index));
        if (section.empty())
            throw fail("no section");
        const auto text = [&](float value) {
            std::string shown = format(spec, value);
            if (shown.empty())
                throw fail("its value has no text");
            return shown;
        };
        const bool listed = spec.kind == Kind::toggle || spec.kind == Kind::choice;

        out += index == 0 ? "\n    {" : ",\n    {";
        quote(out, "id");
        out += ": ";
        quote(out, spec.key);
        field(out, "name", spec.name);
        field(out, "section", section);
        field(out, "kind", spec.kind == Kind::toggle ? "toggle" : spec.kind == Kind::choice ? "choice" : "continuous");
        if (listed) {
            out += ", \"choices\": [";
            if (std::size(spec.choices) == 0) {
                // A table may leave a toggle's two states to its value text.
                if (spec.kind != Kind::toggle)
                    throw fail("a choice with no choices");
                quote(out, text(spec.min));
                out += ", ";
                quote(out, text(spec.max));
            }
            for (std::size_t i = 0; i < std::size(spec.choices); ++i) {
                if (i > 0)
                    out += ", ";
                quote(out, spec.choices[i]);
            }
            out += "]";
        } else {
            const auto unit = unitName(spec.unit);
            if (!unit)
                throw fail("its unit has no name in hba/core/param_reference.h");
            field(out, "unit", *unit);
            field(out, "min", text(spec.min));
            field(out, "max", text(spec.max));
        }
        field(out, "default", text(spec.def));
        out += ", \"automatable\": ";
        out += spec.automatable ? "true" : "false";
        if (const std::string_view description = describe(spec); !description.empty())
            field(out, "description", description);
        out += "}";
        ++index;
    }
    out += "\n  ]\n}\n";
    return out;
}

template <typename Specs, typename Format, typename SectionOf>
std::string parameterReferenceJson(std::string_view slug, const Specs& specs, Format&& format, SectionOf&& sectionOf) {
    return parameterReferenceJson(slug, specs, std::forward<Format>(format), std::forward<SectionOf>(sectionOf),
                                  [](const auto&) { return std::string_view(); });
}

// Each continuous parameter whose text changes when a host's float 0..1 round trip returns its value: empty when
// none does. The values are each parameter's default, ends and zero, and values as a preset or a typed entry
// holds them (the text of 33 points across the range, read back with `parse(spec, text)`). The round trip is the
// one hba::host::withRoundTripSnap settles to: `fromNormalised(spec, toNormalised(spec, value))`, clamped, until
// it stops moving, so what a host shows is the text of that value.
template <typename Specs, typename ToNormalised, typename FromNormalised, typename Format, typename Parse>
std::vector<std::string> roundTripTextProblems(const Specs& specs, ToNormalised&& toNormalised,
                                               FromNormalised&& fromNormalised, Format&& format, Parse&& parse) {
    std::vector<std::string> problems;
    for (const auto& spec : specs) {
        using Kind = std::remove_cvref_t<decltype(spec.kind)>;
        if (spec.kind == Kind::toggle || spec.kind == Kind::choice)
            continue;
        const float low = static_cast<float>(spec.min);
        const float high = static_cast<float>(spec.max);
        const auto inRange = [&](float v) { return std::clamp(v, low, high); };
        const auto host = [&](float v) {
            v = inRange(v);
            for (int step = 0; step < 8; ++step) {
                const float norm = std::clamp(static_cast<float>(toNormalised(spec, v)), 0.0f, 1.0f);
                const float next = inRange(static_cast<float>(fromNormalised(spec, norm)));
                if (next == v)
                    break;
                v = next;
            }
            return v;
        };
        std::vector<float> values{static_cast<float>(spec.def), low, high};
        if (low < 0.0f && high > 0.0f)
            values.push_back(0.0f);
        for (int i = 0; i <= 32; ++i) {
            const float swept = inRange(static_cast<float>(fromNormalised(spec, static_cast<float>(i) / 32.0f)));
            if (const std::optional<float> typed = parse(spec, std::string(format(spec, swept))))
                values.push_back(inRange(*typed));
        }
        for (const float value : values) {
            const std::string text(format(spec, value));
            const float back = host(value);
            const std::string shown(format(spec, back));
            if (shown == text)
                continue;
            char numbers[64];
            std::snprintf(numbers, sizeof numbers, "%.9g", static_cast<double>(value));
            std::string problem =
                "parameter \"" + std::string(spec.key) + "\": " + numbers + " reads \"" + text + "\", but ";
            std::snprintf(numbers, sizeof numbers, "%.9g", static_cast<double>(back));
            problems.push_back(problem + numbers + ", which a host's float 0..1 round trip returns, reads \"" + shown +
                               "\". Show the value a host returns as the value it stands for: in formatValue, pass it "
                               "through hba::core::withoutRoundTripNoise(value, spec.min, spec.max) "
                               "(hba/core/value_text.h) for noise about zero, or show fewer decimals.");
        }
    }
    return problems;
}

// What is wrong with the reference at `path` against `json`, the one the table generates: empty when they match.
// With HBA_WRITE_PARAMETER_REFERENCE set it writes `json` there instead. Line endings are not compared, so a
// checkout that writes CR LF still matches.
inline std::string checkParameterReference(const std::string& path, std::string_view slug, const std::string& json) {
    if (reference_detail::environment(kWriteParameterReference)) {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file << json;
        return file ? std::string() : "could not write " + path;
    }
    std::ifstream file(path, std::ios::binary);
    const std::string onDisk((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (file.bad() || (!file && !file.eof()) || onDisk.empty() ||
        reference_detail::withoutCarriageReturns(onDisk) != json) {
        return "products/" + std::string(slug) +
               "/docs/parameters.json, which the website's manual lists, is not what the parameter table "
               "generates. Regenerate it: run `python3 factory/manuals/parameters.py " +
               std::string(slug) + "`, or from products/" + std::string(slug) + " after building, `" +
               kWriteParameterReference + "=1 ctest --preset engine -R \"parameter reference\"`. Then commit it.";
    }
    return {};
}

} // namespace hba::core
