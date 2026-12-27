// SPDX-License-Identifier: GPL-3.0-or-later
// A product's presets as its processor keeps them, the same in every product: the factory bank and the player's own
// (hba/host/preset_bank.h), the one the session shows, loading, stepping and saving. The product says what a preset is
// and what loading one sets, in a traits struct:
//
//   struct PresetTraits {
//       using Preset = Preset;              // with a name and a category
//       struct Stores {                     // what a preset sets, in the order the processor passes them
//           juce::AudioProcessorValueTreeState& state;
//           CurveStore& curves;
//           RouteStore& routes;
//       };
//       static constexpr const char* nameProperty = "presetName";  // where the session keeps the preset's name
//       static constexpr std::string_view opening = "Init";        // what a new instance opens on; "" for the first
//       static constexpr auto order = hba::host::PresetOrder::byName;
//       static hba::host::FactoryPresets factory();  // in the .cpp, which includes the generated BinaryData header
//       static auto categoryRank(const std::string& category);     // the library's order of categories
//       static std::optional<Preset> parse(std::string_view json, std::string* error);
//       static std::string serialise(const Preset& preset);
//       static void apply(Stores& stores, const Preset& preset);   // sets what a preset carries
//       static Preset capture(const Stores& stores);               // what is set now, as a preset
//       // Where the product has them: a release's renames, read as the new names (hba::core::Renamed); the player's
//       // own in another order than the factory's; false where the parameters' defaults already are the opening
//       // preset, or the processor loads it itself once its other members exist (the bank then neither loads it nor
//       // moves it to the front); and, for a test, the player's folder somewhere else.
//       static constexpr auto& renamed = kRenamedPresets;
//       static constexpr auto userOrder = hba::host::PresetOrder::byName;
//       static constexpr bool loadsOpening = false;
//       static juce::File userDirectory();
//   };
//   using Presets = hba::host::StudioPresetBank<PresetTraits>;
//
// The processor builds it after the stores, as `presets(state, curves, modulation)`, and its HostPrograms after it.
#pragma once

#include <hba/core/preset_json.h>
#include <hba/host/parameters.h>
#include <hba/host/preset_bank.h>
#include <hba/host/preset_files.h>
#include <hba/host/preset_save.h>
#include <hba/core/user_library.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <studio/Product.h>

#include <algorithm>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hba::host {

// The factory presets as the product's generated BinaryData lists them.
struct FactoryPresets {
    const char* const* names = nullptr;
    const char* const* originalFilenames = nullptr;
    int count = 0;
    const char* (*resource)(const char* name, int& size) = nullptr;
};

// Within a category, the factory presets by name or by file name (the order their files are numbered in); the
// player's own by the same, within each of their folders.
using hba::core::PresetOrder;

template <class Traits> class StudioPresetBank {
  public:
    using Preset = typename Traits::Preset;
    using Stores = typename Traits::Stores;

    // A new instance plays the preset it shows, not the bare defaults. Loading calls setValueNotifyingHost, which is
    // safe here: no host is attached yet, and a host's restore replaces it.
    template <class... Rest>
    explicit StudioPresetBank(juce::AudioProcessorValueTreeState& state, Rest&&... rest)
        : stores_{state, std::forward<Rest>(rest)...} {
        scan();
        if constexpr (loadsOpening())
            load(Traits::opening.empty() ? 0 : currentIndex());
    }

    StudioPresetBank(const StudioPresetBank&) = delete;
    StudioPresetBank& operator=(const StudioPresetBank&) = delete;

    // Reads the player's folder again, after the factory bank. The preset a new instance opens on leads the list (and
    // its category, the first), so the arrows beside its name walk on from it and come back to it.
    void scan() {
        std::optional<std::pair<std::string, std::string>> selected;
        if (selected_ >= 0 && selected_ < std::ssize(presets_)) {
            const auto& preset = presets_[static_cast<std::size_t>(selected_)];
            selected.emplace(preset.name, preset.category);
        }
        const bool wasUser = selected_ >= factoryCount_;
        presets_ = factoryPresets();
        factoryCount_ = static_cast<int>(presets_.size());
        appendUserPresets(presets_, userDirectory(), parseUser, kUserPresetCategory.data(),
                          userOrder() == PresetOrder::byName);
        selected_ = selected ? indexOf(selected->first, selected->second, wasUser) : -1;
        libraryScan.changed();
    }

    hba::core::PresetScan libraryScan;
    PresetSelection selection;

    // Every preset, the factory's first, in the library's order.
    const std::vector<Preset>& all() const noexcept { return presets_; }

    // What loading sets, for a processor that wires more into it once its other members exist.
    Stores& stores() noexcept { return stores_; }

    // The preset the session shows, as the bank names it now; the opening preset while the session names none.
    std::string currentName() const {
        auto name = session().getProperty(nameId(), toJuce(Traits::opening)).toString().toStdString();
        if constexpr (requires { Traits::renamed; })
            return presetNameNow(presets_, std::move(name), Traits::renamed);
        else
            return name;
    }

    void setCurrentName(const std::string& name) { session().setProperty(nameId(), toJuce(name), nullptr); }

    // The session names no preset, and so shows the opening one.
    void clearCurrentName() {
        session().removeProperty(nameId(), nullptr);
        selected_ = -1;
    }

    int selectedIndex() const { return selected_; }

    // Where the session's preset is in all(); -1 when it is none of them (stepping then starts from the first). Two
    // entries can share a name, as when the player saves under a factory preset's name, and the session keeps only
    // the name: the entry loaded or saved last is the one meant while the session still names it, through a rescan
    // and the library naming it again. A cleared or restored session means the first preset with its name.
    int currentIndex() const {
        const auto name = currentName();
        if (selected_ >= 0 && selected_ < std::ssize(presets_) &&
            presets_[static_cast<std::size_t>(selected_)].name == name)
            return selected_;
        const auto found =
            std::find_if(presets_.begin(), presets_.end(), [&](const Preset& p) { return p.name == name; });
        return found == presets_.end() ? -1 : static_cast<int>(found - presets_.begin());
    }

    // An index all() does not have loads nothing.
    void load(int index) {
        if (index < 0 || index >= std::ssize(presets_))
            return;
        const auto& preset = presets_[static_cast<std::size_t>(index)];
        Traits::apply(stores_, preset);
        selected_ = index;
        selection.publish(session(), nameId(), toJuce(preset.name),
                          index >= factoryCount_ ? PresetSelection::Origin::user : PresetSelection::Origin::factory);
    }

    void step(int delta) {
        if (const int next = wrappedStepIndex(currentIndex(), delta, static_cast<int>(presets_.size())); next >= 0)
            load(next);
    }

    // What is set now, as one of the player's presets (hba/host/preset_save.h), which the session then shows.
    PresetSaveResult save(const std::string& name, bool replace = false) {
        Preset preset = Traits::capture(stores_);
        preset.name = trimPresetName(name);
        preset.category = std::string(kUserPresetCategory);
        auto result = writeUserPreset(userDirectory(), preset.name, Traits::serialise(preset), replace);
        if (!result)
            return result;
        userPresetWritten(preset.name, preset.category);
        return result;
    }

    void userPresetWritten(const std::string& name, const std::string& category) {
        scan();
        selected_ = indexOf(name, category, true);
        selection.publish(session(), nameId(), toJuce(name), PresetSelection::Origin::user);
    }

    // After the host restores a session: a factory preset's old name in it is written as its new one.
    void reloadFromState() {
        selected_ = -1;
        if constexpr (requires { Traits::renamed; }) {
            if (!session().hasProperty(nameId()))
                return;
            const auto saved = session().getProperty(nameId()).toString().toStdString();
            if (auto now = presetNameNow(presets_, saved, Traits::renamed); now != saved)
                setCurrentName(now);
        }
    }

    static juce::File userDirectory() {
        if constexpr (requires { Traits::userDirectory(); })
            return Traits::userDirectory();
        else
            return studioUserDirectory(hba::product::name, "Presets");
    }

    // How the player's presets are read: the scan lists a file only when this reads it, and the library imports one
    // only then (HostPrograms::readerOf). A file it cannot read is named in the log.
    static std::optional<Preset> parseUser(std::string_view json) {
        std::string error;
        auto preset = Traits::parse(json, &error);
        if (!preset) {
            const auto root = hba::core::Json::parse(json, nullptr, false);
            const auto name = root.is_object() ? hba::core::jsonStringOr(root, "name", "(unnamed)") : "(unreadable)";
            juce::Logger::writeToLog(juce::String(hba::product::name) + " skipped the user preset \"" +
                                     juce::String(name) + "\": " + juce::String(error));
        }
        return preset;
    }

  private:
    static constexpr bool loadsOpening() {
        if constexpr (requires { Traits::loadsOpening; })
            return Traits::loadsOpening;
        else
            return true;
    }

    static constexpr PresetOrder userOrder() {
        if constexpr (requires { Traits::userOrder; })
            return Traits::userOrder;
        else
            return Traits::order;
    }

    // The factory's presets never change, so a process reads them once, for its first instance.
    static const std::vector<Preset>& factoryPresets() {
        static const auto presets = [] {
            const auto factory = Traits::factory();
            return scanFactoryPresets<Preset>(factory.names, factory.originalFilenames, factory.count, factory.resource,
                                              parseFactory, Traits::categoryRank, Traits::order == PresetOrder::byFile,
                                              hba::core::firstPreset<Traits>());
        }();
        return presets;
    }

    static std::optional<Preset> parseFactory(std::string_view json) { return Traits::parse(json, nullptr); }

    static const juce::Identifier& nameId() {
        static const juce::Identifier id{Traits::nameProperty};
        return id;
    }

    juce::ValueTree& session() const { return stores_.state.state; }

    int indexOf(const std::string& name, const std::string& category, bool user) const {
        const auto boundary = presets_.begin() + factoryCount_;
        const auto end = user ? presets_.end() : boundary;
        const auto found = std::find_if(user ? boundary : presets_.begin(), end,
                                        [&](const Preset& p) { return p.name == name && p.category == category; });
        return found == end ? -1 : static_cast<int>(found - presets_.begin());
    }

    Stores stores_;
    std::vector<Preset> presets_;
    int factoryCount_ = 0;
    int selected_ = -1;
};

} // namespace hba::host
