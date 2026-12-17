// SPDX-License-Identifier: AGPL-3.0-or-later
// What a kit sets beside the host parameters, as the session keeps it: the matrix's routes with the macros' names, the
// Motion curves, and the kit's document (each pad's sound, lock and label, and the beat). A kit is the platform's
// preset: the factory's are recipes (presets/*.json), the player's are saved in ~/Music/Human Being Audio/Kindred/Kits.
#pragma once

#include <hba/host/curve_store.h>
#include <hba/host/route_store.h>
#include <hba/host/studio_preset_bank.h>
#include <kd/preset.h>

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace kd {

struct RouteCodec {
    using Routes = ModRoutes;
    using Names = MacroNames;
    static constexpr auto defaultRoutes = &kd::defaultRoutes;
    static constexpr auto missingRoutes = &kd::defaultRoutes;
    static constexpr auto defaultNames = &kd::defaultMacroNames;
    static constexpr auto writeRoutes = &kd::serialiseRoutes;
    static constexpr auto readRoutes = &kd::parseRoutes;
    static constexpr auto writeNames = &kd::serialiseMacroNames;
    static constexpr auto readNames = &kd::parseMacroNames;
};
using RouteStore = hba::host::RouteStore<RouteCodec>;
using CurveStore = hba::host::CurveStore<kModCount>;

// The kit's document in the state tree, so the host saves it with the session. Message thread only.
class KitStore {
  public:
    explicit KitStore(juce::AudioProcessorValueTreeState& state);
    const Kit& get() const { return kit_; }
    // A kit from outside the browser (a preset, an undo step): the browser is told at once, and finds its sounds.
    // `seed` is what a recipe's pads draw with.
    void set(const Kit& kit, std::uint64_t seed = 0);
    // The browser's own edit, which it has already played.
    void keep(const Kit& kit);
    std::uint64_t seed() const { return seed_; }
    // Changes whenever the document does.
    std::uint64_t revision() const { return revision_; }
    // After the host restores a session; the browser restores from it. A session saved before a recipe's pads were
    // drawn draws them as its preset does: `seed` is the preset's.
    void reloadFromState(std::uint64_t seed);
    // A session's kit: an empty one when it keeps none, nothing when the one it keeps is damaged.
    static std::optional<Kit> read(const juce::ValueTree& session);
    std::function<void()> onChange;

  private:
    void write();
    juce::AudioProcessorValueTreeState& state_;
    Kit kit_;
    std::uint64_t seed_ = 0, revision_ = 0;
};

struct PresetTraits {
    using Preset = kd::Preset;
    struct Stores {
        juce::AudioProcessorValueTreeState& state;
        CurveStore& curves;
        RouteStore& routes;
        KitStore& kit;
    };
    static constexpr const char* nameProperty = "KindredKitName";
    static constexpr std::string_view opening = "";
    static constexpr auto order = hba::host::PresetOrder::byFile;
    static constexpr auto userOrder = hba::host::PresetOrder::byName;

    static hba::host::FactoryPresets factory();
    // The factory's categories, in the library's order.
    static constexpr std::array<std::string_view, 4> kCategories{"Drums", "Motion", "Textures", "Tuned"};
    static int categoryRank(const std::string& category);
    static juce::File userDirectory();
    static std::optional<Preset> parse(std::string_view json, std::string* error) { return parsePreset(json, error); }
    static std::string serialise(const Preset& preset) { return serialisePreset(preset); }
    // Every parameter, the curves, routes and macros' names, and the kit's document; a locked pad keeps its sound.
    static void apply(Stores& stores, const Preset& preset);
    static Preset capture(const Stores& stores);
};

using Presets = hba::host::StudioPresetBank<PresetTraits>;

} // namespace kd
