// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ln/preset.h"

#include "ln/renamed.h"

#include <hba/core/preset_codec.h>

#include <algorithm>
#include <utility>

namespace ln {

namespace {
using hba::core::Json;

struct Format {
    static constexpr const auto& kParams = ln::kParams;
    static constexpr int kIndent = 2;
    static constexpr auto kFloats = hba::core::Floats::widened;
    static constexpr auto kVia = hba::core::Via::ignored;
    static constexpr std::span<const hba::core::Renamed> kRenamed = kRenamedLabels;

    static std::optional<ParamId> findParam(std::string_view key) { return ln::findParam(key); }
    // Touch Play is the player's, and a preset that named it would not open in Subprint before it.
    static bool carries(ParamId id) { return id != ParamId::touchPlay; }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static std::optional<ModSource> findSource(std::string_view name) { return findModSource(name); }
    static std::string_view sourceName(ModSource s) { return modSourceInfo(s).name; }
    static std::optional<ModDest> findDest(std::string_view key) {
        const auto id = ln::findParam(key);
        return id ? modDestFor(*id) : std::nullopt;
    }
    static std::string_view destKey(ModDest d) { return spec(modDestInfo(d).param).key; }
    static std::string curveKey(int mod) { return modCurveKey(mod); }
    static bool playsCurve(const Params& params, int mod) {
        return params.choice(modParam(mod, ModField::shape)) == static_cast<int>(ModShape::custom);
    }
};
using Codec = hba::core::PresetCodec<Format>;

// A preset that carries its own routes names its own macros, or names none.
void namesFollowRoutes(const Json& root, Patch& patch) {
    if (root.contains("modMatrix") && !root.contains("macroNames"))
        patch.macroNames = {};
}

std::optional<Patch> readPatch(const Json& root, std::string* error) {
    if (!root.is_object()) {
        hba::core::setPresetError(error, "a print must be a JSON object");
        return std::nullopt;
    }
    Preset preset;
    for (const auto& [key, value] : root.items())
        if (!Codec::readFlat(key, value, preset, error))
            return std::nullopt;
    namesFollowRoutes(root, preset);
    return preset;
}

void writePatch(Json& root, const Patch& patch) {
    Codec::writeParams(root, patch.params);
    Codec::writeCurves(root, patch);
    Codec::writeMatrix(root, patch);
}
} // namespace

std::string modCurveKey(int mod) { return "mod" + std::to_string(mod + 1) + "Curve"; }

std::optional<Preset> parsePreset(std::string_view json, std::string* error) {
    const auto root = Codec::parseObject(json, error);
    if (!root)
        return std::nullopt;
    Preset preset;
    for (const auto& [key, value] : root->items()) {
        if (key == "autoPrint") {
            if (!value.is_boolean()) {
                hba::core::setPresetError(error, "\"autoPrint\" must be a boolean");
                return std::nullopt;
            }
            preset.autoPrint = value.get<bool>();
        } else if (key == "printRoot") {
            if (!value.is_number_integer()) {
                hba::core::setPresetError(error, "\"printRoot\" must be an integer MIDI note");
                return std::nullopt;
            }
            preset.printRoot = std::clamp(value.get<int>(), 12, 84);
        } else if (key == "printStacks") {
            if (!value.is_number_integer()) {
                hba::core::setPresetError(error, "\"printStacks\" must be an integer");
                return std::nullopt;
            }
            preset.printStacks = std::clamp(value.get<int>(), 0, 2);
        } else if (key == "prints") {
            if (!value.is_array() || value.size() > static_cast<std::size_t>(kMaxPresetPrints)) {
                hba::core::setPresetError(error, "\"prints\" must be a list of up to " +
                                                     std::to_string(kMaxPresetPrints) + " prints");
                return std::nullopt;
            }
            for (const auto& print : value) {
                auto patch = readPatch(print, error);
                if (!patch)
                    return std::nullopt;
                preset.prints.push_back(std::move(*patch));
            }
        } else if (!Codec::readFlat(key, value, preset, error)) {
            return std::nullopt;
        }
    }
    namesFollowRoutes(*root, preset);
    if (preset.params[ParamId::genMix] > 0.01f)
        preset.autoPrint = true;
    return preset;
}

std::string serialisePreset(const Preset& preset) {
    Json root = Json::object();
    root["name"] = preset.name;
    root["category"] = preset.category;
    if (preset.autoPrint || preset.params[ParamId::genMix] > 0.01f)
        root["autoPrint"] = true;
    if (preset.printRoot != kDefaultPrintRoot)
        root["printRoot"] = preset.printRoot;
    if (preset.printStacks > 0)
        root["printStacks"] = std::clamp(preset.printStacks, 0, 2);
    for (const auto& print : preset.prints) {
        auto patch = Json::object();
        writePatch(patch, print);
        root["prints"].push_back(std::move(patch));
    }
    writePatch(root, preset);
    return Codec::dump(root);
}

std::vector<PrintRecipe> printRecipes(const Preset& preset, double sampleRate, double bpm) {
    const auto recipe = [&](const Patch& patch) { return PrintRecipe{patch, sampleRate, bpm, preset.printRoot}; };
    if (!preset.prints.empty()) {
        std::vector<PrintRecipe> recipes;
        for (const auto& print : preset.prints)
            recipes.push_back(recipe(print));
        return recipes;
    }
    if (!preset.autoPrint && preset.params[ParamId::genMix] <= 0.01f)
        return {};
    return std::vector(static_cast<std::size_t>(1 + std::clamp(preset.printStacks, 0, 2)), recipe(preset));
}

void keepPrints(Preset& preset, const std::vector<PrintRecipe>& prints) {
    if (prints.empty())
        return;
    preset.autoPrint = true;
    preset.printRoot = std::clamp(prints.front().root, 12, 84);
    preset.printStacks = std::clamp(static_cast<int>(prints.size()) - 1, 0, 2);
    preset.prints.clear();
    const auto own = printRecipes(preset, prints.front().sampleRate, prints.front().bpm);
    if (std::equal(own.begin(), own.end(), prints.begin(), prints.end(), [&](const auto& a, const auto& b) {
            const auto kind = &a == &own.front() ? PrintKind::first : PrintKind::stacked;
            return a.macroNames == b.macroNames && printsAlike(a, {b, a.sampleRate, a.bpm, a.root}, kind);
        }))
        return;
    preset.prints.assign(prints.begin(), prints.end());
}

std::optional<Patch> parsePatch(std::string_view json) { return readPatch(Json::parse(json, nullptr, false), nullptr); }

std::string serialisePatch(const Patch& patch) {
    auto root = Json::object();
    writePatch(root, patch);
    return root.dump();
}

ModRoutes parseRoutes(std::string_view json) { return Codec::parseRoutes(json, ModRoutes{}); }
std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseRoutes(routes); }

} // namespace ln
