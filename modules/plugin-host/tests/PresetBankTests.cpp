// SPDX-License-Identifier: GPL-3.0-or-later
// Every product's preset bank (hba/host/studio_preset_bank.h), over a bank of its own: two parameters, five factory
// presets in memory and the player's folder in a scratch folder. Built into one product's plug-in tests, as it needs
// JUCE and the product's identity, not the product.
#include <hba/host/host_programs.h>
#include <hba/host/studio_preset_bank.h>
#include <hba/host/user_library.h>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <barrier>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

struct Patch {
    std::string name;
    std::string category;
    float level = 0.0f;
    float tone = 0.0f;
};

std::optional<Patch> parsePatch(std::string_view json, std::string* error) {
    const auto root = hba::core::Json::parse(json, nullptr, false);
    if (!root.is_object() || !root.contains("level")) {
        if (error != nullptr)
            *error = "no level";
        return std::nullopt;
    }
    return Patch{hba::core::jsonStringOr(root, "name"), hba::core::jsonStringOr(root, "category"),
                 root.value("level", 0.0f), root.value("tone", 0.0f)};
}

std::string serialisePatch(const Patch& patch) {
    hba::core::Json root;
    root["name"] = patch.name;
    root["category"] = patch.category;
    root["level"] = patch.level;
    root["tone"] = patch.tone;
    return root.dump();
}

// Listed out of order, as a generated BinaryData lists its files.
constexpr std::array<const char*, 5> kResources{"zeta_json", "init_json", "beta_json", "old_json", "alpha_json"};
constexpr std::array<const char*, 5> kFiles{"02_zeta.json", "01_init.json", "03_beta.json", "04_old.json",
                                            "05_alpha.json"};
constexpr std::array<std::string_view, 5> kTexts{
    R"({"name": "Zeta", "category": "Leads", "level": 0.9, "tone": 0.1})",
    R"({"name": "Init", "category": "Init", "level": 0.5, "tone": 0.5})",
    R"({"name": "Beta", "category": "Bass", "level": 0.2, "tone": 0.8})",
    R"({"name": "New Name", "category": "Leads", "level": 0.7, "tone": 0.3})",
    R"({"name": "Alpha", "category": "Bass", "level": 0.1, "tone": 0.9})",
};

const char* resource(const char* name, int& size) {
    for (std::size_t i = 0; i < kResources.size(); ++i)
        if (std::string_view(name) == kResources[i]) {
            size = static_cast<int>(kTexts[i].size());
            return kTexts[i].data();
        }
    size = 0;
    return nullptr;
}

juce::File& scratchFolder() {
    static juce::File folder;
    return folder;
}

constexpr std::array<hba::core::Renamed, 1> kRenamed{{{"Old Name", "New Name"}}};

struct Traits {
    using Preset = Patch;
    struct Stores {
        juce::AudioProcessorValueTreeState& state;
    };
    static constexpr const char* nameProperty = "patchName";
    static constexpr std::string_view opening = "Beta";
    static constexpr auto order = hba::host::PresetOrder::byName;
    static constexpr auto& renamed = kRenamed;

    static hba::host::FactoryPresets factory() {
        return {kResources.data(), kFiles.data(), static_cast<int>(kResources.size()), resource};
    }
    static int categoryRank(const std::string& category) { return category == "Init" ? 0 : 1; }
    static std::optional<Patch> parse(std::string_view json, std::string* error) { return parsePatch(json, error); }
    static std::string serialise(const Patch& patch) { return serialisePatch(patch); }
    static void apply(Stores& stores, const Patch& patch) {
        stores.state.getParameter("level")->setValueNotifyingHost(patch.level);
        stores.state.getParameter("tone")->setValueNotifyingHost(patch.tone);
    }
    static Patch capture(const Stores& stores) {
        Patch patch;
        patch.level = stores.state.getParameter("level")->getValue();
        patch.tone = stores.state.getParameter("tone")->getValue();
        return patch;
    }
    static juce::File userDirectory() { return scratchFolder(); }
};

struct OpensOnFirst : Traits {
    static constexpr std::string_view opening = "";
};

struct ByFile : Traits {
    static constexpr auto order = hba::host::PresetOrder::byFile;
};

struct DefaultsOpen : ByFile {
    static constexpr auto userOrder = hba::host::PresetOrder::byName;
    static constexpr bool loadsOpening = false;
};

struct Counted : DefaultsOpen {
    static inline std::atomic<int> parsed{0};
    static std::optional<Patch> parse(std::string_view json, std::string* error) {
        ++parsed;
        return parsePatch(json, error);
    }
};

struct Processor final : juce::AudioProcessor {
    Processor() : juce::AudioProcessor(BusesProperties()) {}
    const juce::String getName() const override { return "Bank"; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}

    static juce::AudioProcessorValueTreeState::ParameterLayout layout() {
        juce::AudioProcessorValueTreeState::ParameterLayout parameters;
        parameters.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"level", 1}, "Level",
                                                                   juce::NormalisableRange<float>(0.0f, 1.0f), 0.0f));
        parameters.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"tone", 1}, "Tone",
                                                                   juce::NormalisableRange<float>(0.0f, 1.0f), 0.0f));
        return parameters;
    }

    juce::AudioProcessorValueTreeState state{*this, nullptr, "Bank", layout()};
};

// A fresh player's folder, removed when the test ends.
struct Session {
    Session() {
        scratchFolder() = juce::File::getSpecialLocation(juce::File::tempDirectory)
                              .getChildFile("hba-preset-bank-" + juce::Uuid().toString());
        REQUIRE(scratchFolder().createDirectory());
    }
    ~Session() { scratchFolder().deleteRecursively(); }
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    void write(const juce::String& file, const std::string& text) const {
        REQUIRE(scratchFolder().getChildFile(file).replaceWithText(juce::String::fromUTF8(text.c_str())));
    }

    Processor processor;
};

template <class Bank> std::vector<std::string> names(const Bank& bank) {
    std::vector<std::string> out;
    for (const auto& preset : bank.all())
        out.push_back(preset.category + "/" + preset.name);
    return out;
}

float level(Processor& processor) { return processor.state.getParameter("level")->getValue(); }

} // namespace

TEST_CASE("A bank lists its opening preset first, then by category and name, then the player's presets",
          "[preset-bank]") {
    Session session;
    session.write("Mine.json", R"({"name": "Mine", "category": "Leads", "level": 0.3})");
    session.write("a.json", R"({"name": "Zed", "level": 0.3})");
    session.write("b.json", R"({"name": "Abe", "level": 0.3})");
    session.write("Broken.json", R"({"name": "Broken"})");
    hba::host::StudioPresetBank<Traits> bank(session.processor.state);
    CHECK(names(bank) == std::vector<std::string>{"Bass/Beta", "Init/Init", "Bass/Alpha", "Leads/New Name",
                                                  "Leads/Zeta", "User/Abe", "User/Mine", "User/Zed"});
    CHECK(bank.currentName() == "Beta");
    CHECK(bank.currentIndex() == 0);
    CHECK(level(session.processor) == 0.2f);

    hba::host::StudioPresetBank<ByFile> byFile(session.processor.state);
    CHECK(names(byFile) == std::vector<std::string>{"Bass/Beta", "Init/Init", "Leads/Zeta", "Leads/New Name",
                                                    "Bass/Alpha", "User/Zed", "User/Abe", "User/Mine"});
}

TEST_CASE("Instances opened at once read the factory's presets once between them, each into a bank of its own",
          "[preset-bank]") {
    using Bank = hba::host::StudioPresetBank<Counted>;
    constexpr std::size_t kInstances = 8;
    Session session;
    std::array<Processor, kInstances> processors;
    std::array<std::unique_ptr<Bank>, kInstances> banks;
    std::barrier start(static_cast<std::ptrdiff_t>(kInstances));
    std::vector<std::thread> threads;
    for (std::size_t i = 0; i < kInstances; ++i)
        threads.emplace_back([&, i] {
            start.arrive_and_wait();
            banks[i] = std::make_unique<Bank>(processors[i].state);
        });
    for (auto& thread : threads)
        thread.join();

    CHECK(Counted::parsed == static_cast<int>(kResources.size()));
    const std::vector<std::string> factory{"Init/Init", "Leads/Zeta", "Bass/Beta", "Leads/New Name", "Bass/Alpha"};
    for (const auto& bank : banks)
        CHECK(names(*bank) == factory);

    const_cast<std::vector<Patch>&>(banks[0]->all())[0].name = "Changed"; // the bank's own, not const
    CHECK(names(*banks[1]) == factory);
    CHECK(names(Bank(session.processor.state)) == factory);
    banks[0]->scan();
    CHECK(names(*banks[0]) == factory);
}

TEST_CASE("A bank with no opening preset opens on its first, and an unnamed session shows no name", "[preset-bank]") {
    Session session;
    hba::host::StudioPresetBank<OpensOnFirst> bank(session.processor.state);
    CHECK(bank.all().front().name == "Init");
    CHECK(bank.currentName() == "Init");
    session.processor.state.state.removeProperty("patchName", nullptr);
    CHECK(bank.currentName().empty());
    CHECK(bank.currentIndex() == -1);
    bank.step(1);
    CHECK(bank.currentName() == "Init");
}

TEST_CASE("A bank whose opening preset is the defaults loads nothing, keeps its order and can forget the name",
          "[preset-bank]") {
    Session session;
    session.write("a.json", R"({"name": "Zed", "level": 0.3})");
    session.write("b.json", R"({"name": "Abe", "level": 0.3})");
    hba::host::StudioPresetBank<DefaultsOpen> bank(session.processor.state);
    CHECK(names(bank) == std::vector<std::string>{"Init/Init", "Leads/Zeta", "Bass/Beta", "Leads/New Name",
                                                  "Bass/Alpha", "User/Abe", "User/Zed"});
    CHECK(level(session.processor) == 0.0f);
    CHECK_FALSE(session.processor.state.state.hasProperty("patchName"));
    CHECK(bank.currentName() == "Beta");
    bank.load(1);
    CHECK(bank.currentName() == "Zeta");
    bank.clearCurrentName();
    CHECK_FALSE(session.processor.state.state.hasProperty("patchName"));
    CHECK(bank.currentName() == "Beta");
}

TEST_CASE("Loading names the preset in the session; an index the bank lacks loads nothing; stepping wraps",
          "[preset-bank]") {
    Session session;
    hba::host::StudioPresetBank<Traits> bank(session.processor.state);
    const int count = static_cast<int>(bank.all().size());
    bank.load(4);
    CHECK(bank.currentName() == "Zeta");
    CHECK(session.processor.state.state.getProperty("patchName").toString() == "Zeta");
    CHECK(level(session.processor) == 0.9f);
    bank.load(count);
    bank.load(-1);
    CHECK(bank.currentName() == "Zeta");
    bank.step(1);
    CHECK(bank.currentIndex() == 0);
    bank.step(-1);
    CHECK(bank.currentIndex() == count - 1);
    bank.setCurrentName("Not In The Bank");
    CHECK(bank.currentIndex() == -1);
    bank.step(-1);
    CHECK(bank.currentIndex() == 0);
}

TEST_CASE("A session naming a factory preset by its old name shows its new one, unless the player has the old",
          "[preset-bank]") {
    Session session;
    hba::host::StudioPresetBank<Traits> bank(session.processor.state);
    bank.setCurrentName("Old Name");
    CHECK(bank.currentName() == "New Name");
    CHECK(bank.currentIndex() == 3);
    bank.reloadFromState();
    CHECK(session.processor.state.state.getProperty("patchName").toString() == "New Name");

    session.write("Old Name.json", R"({"name": "Old Name", "level": 0.4})");
    bank.scan();
    bank.setCurrentName("Old Name");
    CHECK(bank.currentName() == "Old Name");
}

TEST_CASE("Saving writes the player's preset, lists it and shows it; a name in use asks before replacing",
          "[preset-bank]") {
    Session session;
    hba::host::StudioPresetBank<Traits> bank(session.processor.state);
    session.processor.state.getParameter("level")->setValueNotifyingHost(0.6f);

    const auto saved = bank.save("  Keeper ");
    REQUIRE(saved);
    CHECK(saved.name == "Keeper");
    CHECK(bank.currentName() == "Keeper");
    CHECK(names(bank).back() == "User/Keeper");
    const auto read = parsePatch(scratchFolder().getChildFile("Keeper.json").loadFileAsString().toStdString(), nullptr);
    REQUIRE(read);
    CHECK(read->category == "User");
    CHECK(read->level == 0.6f);

    session.processor.state.getParameter("level")->setValueNotifyingHost(0.1f);
    const auto again = bank.save("Keeper");
    CHECK(again.status == hba::host::PresetSaveStatus::exists);
    CHECK(again.existing == "Keeper");
}

TEST_CASE("A player's preset saved under a factory preset's name is the one the arrows step from", "[preset-bank]") {
    Session session;
    hba::host::StudioPresetBank<Traits> bank(session.processor.state);
    bank.load(1);
    REQUIRE(bank.currentName() == "Init");
    REQUIRE(bank.save("Init"));
    const int count = static_cast<int>(bank.all().size());
    REQUIRE(names(bank).back() == "User/Init");
    CHECK(bank.currentIndex() == count - 1);
    bank.step(1);
    CHECK(bank.currentIndex() == 0);
    bank.step(-1);
    CHECK(bank.currentIndex() == count - 1);
    bank.load(1);
    CHECK(bank.currentIndex() == 1);

    const auto current = [&] {
        const int at = bank.currentIndex();
        return at < 0 ? std::string() : names(bank)[static_cast<std::size_t>(at)];
    };
    bank.load(count - 1);
    session.write("Abe.json", R"({"name": "Abe", "level": 0.3})");
    bank.scan();
    CHECK(current() == "User/Init");
    // The library reads the list again and names the shown preset again.
    bank.setCurrentName("Init");
    CHECK(current() == "User/Init");
    bank.clearCurrentName();
    CHECK(current() == "Bass/Beta");
    bank.setCurrentName("Init");
    CHECK(current() == "Init/Init");
    const auto all = names(bank);
    bank.load(static_cast<int>(std::find(all.begin(), all.end(), "User/Init") - all.begin()));
    REQUIRE(current() == "User/Init");
    bank.reloadFromState();
    CHECK(current() == "Init/Init");
}

TEST_CASE("Renaming the selected user preset keeps its folder and unsaved sound", "[preset-rename]") {
    Session session;
    REQUIRE(scratchFolder().getChildFile("Bass").createDirectory());
    session.write("Bass/Original.json", R"({"name":"Original","level":0.3})");
    session.write("Init.json", R"({"name":"Init","level":0.4})");
    auto& state = session.processor.state;
    hba::host::StudioPresetBank<Traits> bank(state);
    auto programs = hba::host::HostPrograms::bankOf(bank);
    REQUIRE(names(bank).back() == "Bass/Original");
    programs.load(static_cast<int>(bank.all().size()) - 1);
    state.getParameter("level")->setValueNotifyingHost(0.75f);
    REQUIRE(scratchFolder().getChildFile("Bass/Original.json").deleteFile());
    session.write("Bass/Init.json", R"({"name":"Init","level":0.3})");
    programs.userPresetWritten("Init", "Bass");
    CHECK(programs.currentName() == "Init");
    REQUIRE(names(bank).back() == "Bass/Init");
    CHECK(bank.selectedIndex() == static_cast<int>(bank.all().size()) - 1);
    CHECK(state.getParameter("level")->getValue() == 0.75f);
}

TEST_CASE("The host's program list and the library read the bank as they read every product's", "[preset-bank]") {
    Session session;
    hba::host::StudioPresetBank<Traits> bank(session.processor.state);
    auto programs = hba::host::HostPrograms::bankOf(bank);
    CHECK(programs.names().front() == "Beta");
    CHECK(programs.userFolder == scratchFolder());
    CHECK(programs.reads(R"({"name": "Fine", "level": 0.5})"));
    CHECK_FALSE(programs.reads(R"({"name": "Broken"})"));
    programs.load(2);
    CHECK(programs.currentName() == "Alpha");
}

TEST_CASE("Two editors starring separate presets keep both additions", "[user-library]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session session;
    const hba::host::UserLibrary a(scratchFolder().getFullPathName()), b(scratchFolder().getFullPathName());
    REQUIRE(a.favouritesFile().isAChildOf(scratchFolder()));
    REQUIRE(a.favourites().empty());
    REQUIRE(b.favourites().empty());
    std::barrier start(2);
    bool saved = false;
    std::thread writer([&] {
        start.arrive_and_wait();
        saved = a.editFavourites([](auto& keys) { keys.emplace_back("Bank/A"); });
    });
    start.arrive_and_wait();
    const bool second = b.editFavourites([](auto& keys) { keys.emplace_back("Bank/B"); });
    writer.join();
    REQUIRE(saved);
    REQUIRE(second);
    auto keys = a.favourites();
    std::sort(keys.begin(), keys.end());
    CHECK(keys == std::vector<std::string>{"Bank/A", "Bank/B"});
}

TEST_CASE("A star cannot erase a damaged library", "[user-library]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session session;
    const hba::host::UserLibrary library(scratchFolder().getFullPathName());
    const auto file = library.shapesFile();
    REQUIRE(file.isAChildOf(scratchFolder()));
    REQUIRE(file.getParentDirectory().createDirectory());
    const juce::String damaged = R"({"shapes":[{"name":"Saved","points":[[0,1,0,"hold"]]}])";
    REQUIRE(file.replaceWithText(damaged));
    CHECK_FALSE(library.editShapeLibrary([](auto& lib) {
        lib.favourites.emplace_back("Gates/Trance");
        return true;
    }));
    CHECK(file.loadFileAsString() == damaged);
    const auto stars = library.favouritesFile();
    REQUIRE(stars.getParentDirectory().createDirectory());
    for (const auto& text : {juce::String("["), juce::String("{}"), juce::String(R"(["Bank/A",3])")}) {
        REQUIRE(stars.replaceWithText(text));
        CHECK_FALSE(library.editFavourites([](auto& keys) { keys.emplace_back("Bank/B"); }));
        CHECK(stars.loadFileAsString() == text);
    }
}

TEST_CASE("A library edit keeps legacy curves and changes written since the shelf opened", "[user-library]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session session;
    const hba::host::UserLibrary a(scratchFolder().getFullPathName()), b(scratchFolder().getFullPathName());
    const auto file = a.shapesFile();
    REQUIRE(file.isAChildOf(scratchFolder()));
    REQUIRE(file.getParentDirectory().createDirectory());
    REQUIRE(file.replaceWithText(R"({"shapes":[{"name":"Saved","points":[[0,1,0,"hold"]]}]})"));
    const auto original = a.shapeLibrary();
    REQUIRE(original.shapes.size() == 1);
    REQUIRE(b.editShapeLibrary([](auto& lib) {
        lib.shapes.push_back({"Riser", hba::dsp::curves::rampUp(), 4.0});
        return true;
    }));
    REQUIRE(a.editShapeLibrary([](auto& lib) {
        lib.favourites.emplace_back("Yours/Saved");
        return true;
    }));
    const auto result = b.shapeLibrary();
    REQUIRE(result.shapes.size() == 2);
    CHECK(result.shapes.front() == original.shapes.front());
    CHECK(result.shapes.back().name == "Riser");
    CHECK(result.favourites == std::vector<std::string>{"Yours/Saved"});
}

TEST_CASE("Only the factory row of a shared name selects its host program", "[preset-bank]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Session session;
    auto& state = session.processor.state;
    hba::host::StudioPresetBank<Traits> bank(state);
    constexpr std::array<std::string_view, 5> list{"Beta", "Alpha", "Init", "New Name", "Zeta"};
    hba::host::HostPrograms programs(session.processor, bank, list);
    REQUIRE(programs.current() == 0);
    REQUIRE(bank.save("Unique"));
    CHECK(programs.current() == 0);
    REQUIRE(bank.save("Init"));
    CHECK(programs.current() == 0);
    session.write("Abe.json", R"({"name": "Abe", "level": 0.3})");
    bank.scan();
    const int user = bank.currentIndex();
    REQUIRE(user >= 0);
    REQUIRE(names(bank)[static_cast<std::size_t>(user)] == "User/Init");
    CHECK(programs.current() == 0);
    SECTION("a subfolder is a user bank even if it shares a factory category") {
        REQUIRE(scratchFolder().getChildFile("Bass").createDirectory());
        session.write("Bass/Init.json", R"({"name": "Init", "level": 0.4})");
        bank.scan();
        REQUIRE(names(bank).back() == "Bass/Init");
        bank.load(static_cast<int>(bank.all().size()) - 1);
        CHECK(programs.current() == 0);
        bank.load(1);
        CHECK(programs.current() == 2);
    }
    SECTION("factory selection with the same display name") {
        bank.load(1);
        CHECK(programs.current() == 2);
        bank.step(1);
        CHECK(programs.current() == 1);
        bank.load(user);
        CHECK(programs.current() == 1);
    }
    SECTION("the saved program survives restore and legacy sessions retain name lookup") {
        auto saved = state.copyState();
        bank.load(1);
        state.replaceState(saved);
        bank.reloadFromState();
        CHECK(programs.current() == 0);
        auto legacy = saved.createCopy();
        legacy.removeProperty(hba::host::kHostProgramProperty, nullptr);
        state.replaceState(legacy);
        bank.reloadFromState();
        CHECK(programs.current() == 2);
    }
}

TEST_CASE("A favourite edit must not rewrite an unreadable shape field", "[user-library]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session session;
    const hba::host::UserLibrary library(scratchFolder().getFullPathName());
    const auto file = library.shapesFile();
    REQUIRE(file.isAChildOf(scratchFolder()));
    REQUIRE(file.getParentDirectory().createDirectory());
    for (const auto& duration : {"16", "\"16\"", "5000", "-4"}) {
        const auto source =
            std::string(R"({"shapes":[{"name":"Saved","points":[[0,1,0,"hold"]],"quarters":)") + duration + "}]}";
        REQUIRE(file.replaceWithText(juce::String(source)));
        bool invoked = false;
        const bool saved = library.editShapeLibrary([&](auto& lib) {
            invoked = true;
            lib.favourites.emplace_back("Gates/Trance");
            return true;
        });
        const auto after = file.loadFileAsString().toStdString();
        CAPTURE(source, saved, after);
        if (std::string_view(duration) == "16") {
            REQUIRE(saved);
            CHECK(library.shapeLibrary().shapes.at(0).quarters == 16.0);
            CHECK(library.shapeLibrary().favourites == std::vector<std::string>{"Gates/Trance"});
        } else {
            CHECK_FALSE(saved);
            CHECK_FALSE(invoked);
            CHECK(after == source);
        }
    }
}
