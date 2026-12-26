// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "kd/preset.h"

#include "kd/model.h"

#include <hba/core/preset_codec.h>

#include <algorithm>
#include <array>

namespace kd {

namespace {
using hba::core::Json;
using hba::core::setPresetError;

struct Format {
    static constexpr const auto& kParams = kd::kParams;
    static constexpr int kIndent = 4;
    static constexpr auto kFloats = hba::core::Floats::shortest;
    static constexpr auto kVia = hba::core::Via::read;
    static constexpr std::string_view kFormat = "kindred-kit";
    static constexpr int kVersion = kPresetVersion;
    static constexpr std::string_view kOlder = "not a Kindred kit this version reads";
    static constexpr std::string_view kCategory = "Kits";

    static std::optional<ParamId> findParam(std::string_view key) { return kd::findParam(key); }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static bool carries(ParamId id) { return presetCarries(id); }
    static std::optional<ModSource> findSource(std::string_view name) { return findModSource(name); }
    static std::string_view sourceName(ModSource s) { return modSourceInfo(s).name; }
    static std::optional<ModDest> findDest(std::string_view key) { return findModDest(key); }
    static std::string_view destKey(ModDest d) { return spec(modDestInfo(d).param).key; }
    static std::string curveKey(int mod) { return modCurveKey(mod); }
    static bool playsCurve(const Params& params, int mod) {
        return params.choice(modParam(mod, ModField::shape)) == static_cast<int>(ModShape::custom);
    }
};
using Codec = hba::core::PresetCodec<Format>;

constexpr std::array<std::string_view, 4> kChains{"A", "B", "AB", "AAAB"};
constexpr std::array<std::string_view, 2> kVariations{"A", "B"};

bool isHex(const std::string& text) {
    return text.size() == 64 &&
           std::ranges::all_of(text, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

std::optional<std::uint8_t> roleOf(const Json& value) {
    if (!value.is_string())
        return std::nullopt;
    const auto name = value.get<std::string>();
    const auto it = std::ranges::find(kRoles, name);
    return it == kRoles.end() ? std::nullopt : std::optional{static_cast<std::uint8_t>(it - kRoles.begin())};
}

Json writeKitInto(Json root, const Kit& kit) {
    Json pads = Json::array();
    for (std::size_t i = 0; i < kPads; ++i) {
        const auto& pad = kit.pads[i];
        Json entry = Json::object();
        entry["label"] = std::string(kRoles[std::min<std::size_t>(kit.labels[i], kRoles.size() - 1)]);
        if (!pad.sha256.empty()) {
            entry["sha256"] = pad.sha256;
            if (!pad.reference.empty())
                entry["reference"] = pad.reference;
            if (!pad.sound.empty())
                entry["sound"] = soundName(pad.sound);
        }
        if (pad.locked)
            entry["locked"] = true;
        if (pad.fill)
            entry["fill"] = true;
        pads.push_back(std::move(entry));
    }
    root["pads"] = std::move(pads);
    root["chain"] = std::string(kChains[static_cast<std::size_t>(kit.beat.chain)]);
    Json patterns = Json::object();
    for (std::size_t v = 0; v < kit.beat.patterns.size(); ++v) {
        Json rows = Json::array();
        for (const auto& row : kit.beat.patterns[v].steps)
            rows.push_back(row);
        patterns[std::string(kVariations[v])] = std::move(rows);
    }
    root["patterns"] = std::move(patterns);
    if (kit.seed != 0)
        root["seed"] = kit.seed;
    return root;
}

bool readPad(const Json& entry, std::size_t i, Kit& kit, std::string* error) {
    const auto fail = [&](const char* what) {
        setPresetError(error, "pad " + std::to_string(i + 1) + ": " + what);
        return false;
    };
    if (!entry.is_object() || !entry.contains("label"))
        return fail("names no label");
    const auto label = roleOf(entry["label"]);
    if (!label)
        return fail("its label is not a role");
    kit.labels[i] = *label;
    auto& pad = kit.pads[i];
    const auto text = [&](const char* key, std::string& out) {
        if (!entry.contains(key))
            return true;
        if (!entry[key].is_string())
            return false;
        out = entry[key].get<std::string>();
        return true;
    };
    const auto flag = [&](const char* key, bool& out) {
        if (!entry.contains(key))
            return true;
        if (!entry[key].is_boolean())
            return false;
        out = entry[key].get<bool>();
        return true;
    };
    if (!text("sha256", pad.sha256) || !text("reference", pad.reference) || !text("sound", pad.sound) ||
        !flag("locked", pad.locked) || !flag("fill", pad.fill))
        return fail("a value has the wrong type");
    if ((!pad.sha256.empty() && !isHex(pad.sha256)) ||
        (!pad.reference.empty() && (pad.sha256.empty() || !isHex(pad.reference))))
        return fail("its sound is not a SHA-256 with a reference");
    if (pad.sha256.empty() && !pad.sound.empty())
        return fail("its sound's name is not one sound's");
    pad.sound = soundName(std::move(pad.sound));
    if (pad.fill && !pad.sha256.empty())
        return fail("a pad to fill names no sound");
    return true;
}

bool readKitFrom(const Json& root, Kit& out, std::string* error) {
    Kit kit;
    if (!root.contains("pads") || !root["pads"].is_array() || root["pads"].size() != kPads) {
        setPresetError(error, "\"pads\" must list nine pads");
        return false;
    }
    for (std::size_t i = 0; i < kPads; ++i)
        if (!readPad(root["pads"][i], i, kit, error))
            return false;
    if (!validLabels(kit.labels)) {
        setPresetError(error, "the first six pads are Kick, Snare, Clap, Closed hat, Open hat and Tom");
        return false;
    }
    const auto chain = root.contains("chain") && root["chain"].is_string()
                           ? std::ranges::find(kChains, root["chain"].get<std::string>())
                           : kChains.end();
    if (chain == kChains.end()) {
        setPresetError(error, "\"chain\" must be A, B, AB or AAAB");
        return false;
    }
    kit.beat.chain = static_cast<Chain>(chain - kChains.begin());
    if (!root.contains("patterns") || !root["patterns"].is_object()) {
        setPresetError(error, "\"patterns\" must hold A and B");
        return false;
    }
    for (std::size_t v = 0; v < kVariations.size(); ++v) {
        const auto key = std::string(kVariations[v]);
        const auto& patterns = root["patterns"];
        if (!patterns.contains(key) || !patterns[key].is_array() || patterns[key].size() != kPads) {
            setPresetError(error, "pattern " + key + " must have nine rows");
            return false;
        }
        for (std::size_t pad = 0; pad < kPads; ++pad) {
            const auto& row = patterns[key][pad];
            if (!row.is_array() || row.size() != kSteps) {
                setPresetError(error, "pattern " + key + " row " + std::to_string(pad + 1) + " must have 16 steps");
                return false;
            }
            for (std::size_t t = 0; t < kSteps; ++t) {
                if (!row[t].is_number_integer() || row[t].get<int>() < 0 || row[t].get<int>() > 127) {
                    setPresetError(error, "a step's velocity is 0 to 127");
                    return false;
                }
                kit.beat.patterns[v].steps[pad][t] = static_cast<std::uint8_t>(row[t].get<int>());
            }
        }
    }
    if (root.contains("seed")) {
        if (!root["seed"].is_number_unsigned()) {
            setPresetError(error, "\"seed\" is a whole number");
            return false;
        }
        kit.seed = root["seed"].get<std::uint64_t>();
    }
    out = std::move(kit);
    return true;
}
} // namespace

std::string soundName(std::string name) {
    std::size_t cut = 256;
    if (name.size() <= cut)
        return name;
    while (cut > 0 && (static_cast<unsigned char>(name[cut]) & 0xc0) == 0x80)
        --cut;
    name.resize(cut);
    return name;
}

std::string modCurveKey(int mod) { return "mod" + std::to_string(std::clamp(mod, 0, kModCount - 1) + 1) + "Curve"; }

std::optional<Preset> parsePreset(std::string_view json, std::string* error) {
    const auto root = Codec::parseObject(json, error);
    if (!root)
        return std::nullopt;
    if (!root->contains("format") || (*root)["format"] != std::string(Format::kFormat)) {
        setPresetError(error, std::string(Format::kOlder));
        return std::nullopt;
    }
    auto preset = Codec::read<Preset>(*root, error);
    if (!preset || !readKitFrom(*root, preset->kit, error))
        return std::nullopt;
    return preset;
}

std::string serialisePreset(const Preset& preset) {
    return Codec::dump(writeKitInto(Codec::write(preset), preset.kit));
}

std::optional<Kit> parseKit(std::string_view json, std::string* error) {
    const auto root = Codec::parseObject(json, error);
    Kit kit;
    if (!root || !readKitFrom(*root, kit, error))
        return std::nullopt;
    return kit;
}

std::string serialiseKit(const Kit& kit) { return writeKitInto(Json::object(), kit).dump(); }

std::uint64_t recipeSeed(std::string_view name) noexcept {
    std::uint64_t hash = 0xcbf29ce484222325ULL;
    for (const auto c : name) {
        hash ^= static_cast<unsigned char>(c);
        hash *= 0x100000001b3ULL;
    }
    return hash;
}

ModRoutes parseRoutes(std::string_view json) { return Codec::parseRoutes(json, defaultRoutes()); }
std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseRoutes(routes); }
std::optional<MacroNames> parseMacroNames(std::string_view json) { return Codec::parseNames<MacroNames>(json); }
std::string serialiseMacroNames(const MacroNames& names) { return Codec::serialiseNames(names); }

} // namespace kd
