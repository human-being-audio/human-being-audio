// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Shots.h"
#include "Account.h"
#include "Studio.h"
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>
#include <catch2/catch_test_case_info.hpp>
#include <chrono>
#include <cstdlib>
#include <iostream>

using namespace afterbar;

namespace {
// No test may reach the system's vault, so every account in this binary starts with one that holds no key and refuses
// to read, write or delete. A test that needs a key holds a Machine, which gives the process's account a fake vault.
// Nor may one read the player's settings: a processor made as a host makes it gets no settings file.
std::atomic<int> refused{0};
std::string refuse(Credential action, const std::string&) {
    if (action == Credential::exists)
        return {};
    ++refused;
    throw std::logic_error("A test reached the default vault. Hold a Machine to give the account a fake one.");
}

class Hermetic final : public Catch::EventListenerBase {
  public:
    using EventListenerBase::EventListenerBase;
    void testRunStarting(const Catch::TestRunInfo&) override {
        Account::systemVault = refuse;
        Processor::playerSettings = [] { return juce::File{}; };
    }
    void testCasePartialStarting(const Catch::TestCaseInfo&, uint64_t) override {
        refused = 0;
        if (auto shared = juce::SharedResourcePointer<Account>::getSharedObjectWithoutCreating())
            (*shared)->reset();
    }
    void testCasePartialEnded(const Catch::TestCaseStats& stats, uint64_t) override {
        if (refused.load() == 0)
            return;
        std::cerr << stats.testInfo->name << " asked the default vault to read, write or delete a key. Hold a "
                  << "Machine (tests/AccountTests.cpp) to give the account a fake vault." << std::endl;
        std::_Exit(EXIT_FAILURE);
    }
};
CATCH_REGISTER_LISTENER(Hermetic)

// The computer's vault as the tests see it: the process's one account, with a fake vault that records every call.
struct Machine {
    struct Vault {
        std::mutex lock;
        std::optional<std::string> saved;
        std::vector<Credential> calls;
        std::string failure, forgetFailure, lookFailure;
        bool onMessageThread = false;
    };
    std::shared_ptr<Vault> vault = std::make_shared<Vault>();
    juce::SharedResourcePointer<Account> account;

    explicit Machine(std::optional<std::string> saved = {}) {
        vault->saved = std::move(saved);
        account->setVault(store());
    }
    // The vault as an account calls it. Another plug-in format of Afterbar open in the same host holds an account of
    // its own over the same vault.
    Account::Vault store() const {
        return [vault = vault](Credential action, const std::string& value) -> std::string {
            std::lock_guard guard(vault->lock);
            vault->calls.push_back(action);
            vault->onMessageThread |= juce::MessageManager::existsAndIsCurrentThread();
            if (action == Credential::exists) {
                if (!vault->lookFailure.empty())
                    throw std::runtime_error(vault->lookFailure);
                return vault->saved ? "saved" : "";
            }
            if (action == Credential::forget) {
                if (!vault->forgetFailure.empty())
                    throw std::runtime_error(vault->forgetFailure);
                vault->saved.reset();
                return {};
            }
            if (!vault->failure.empty())
                throw std::runtime_error(vault->failure);
            if (action == Credential::save)
                return *(vault->saved = value);
            if (!vault->saved)
                throw std::runtime_error("No key saved. Connect to OpenAI.");
            return *vault->saved;
        };
    }
    std::vector<Credential> calls() const {
        std::lock_guard guard(vault->lock);
        return vault->calls;
    }
    int count(Credential action) const {
        const auto all = calls();
        return int(std::count(all.begin(), all.end(), action));
    }
    std::optional<std::string> saved() const {
        std::lock_guard guard(vault->lock);
        return vault->saved;
    }
    void fail(std::string reason) {
        std::lock_guard guard(vault->lock);
        vault->failure = std::move(reason);
    }
};

template <class Ready> void until(Ready ready) {
    const auto end = juce::Time::getMillisecondCounterHiRes() + 2000.;
    while (!ready() && juce::Time::getMillisecondCounterHiRes() < end)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    REQUIRE(ready());
}
template <class T = juce::Button> T& find(juce::Component& root, const char* id) {
    INFO(id);
    auto* c = dynamic_cast<T*>(test::byId(root, id));
    REQUIRE(c);
    return *c;
}
void press(juce::Component& root, const char* id) {
    auto& b = find(root, id);
    INFO(id);
    REQUIRE(b.isVisible());
    REQUIRE(b.isEnabled());
    b.onClick();
}

// One Afterbar instance with its editor open, as a host shows it.
struct Instance {
    Processor p;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    std::vector<std::string> sent;
    std::mutex sending;
    explicit Instance(Song song = exampleSong()) {
        p.prepareToPlay(48000, 480);
        p.book.restore(std::move(song));
        p.services.request = [this](const std::string& key, const std::string&, std::stop_token) -> std::string {
            std::lock_guard guard(sending);
            sent.push_back(key);
            throw std::runtime_error("Offline test.");
        };
        editor.reset(p.createEditor());
        editor->setSize(1192, 820);
        editor->setVisible(true);
    }
    juce::Component& panel() { return find<juce::Component>(*editor, "Panel"); }
    juce::Component& sheet() { return find<juce::Component>(panel(), "Account"); }
    juce::String topBar() { return find(*editor, "OpenAI").getButtonText(); }
    // Unknown reads OpenAI too. The accent shows the editor has drawn a key that is saved or in memory.
    bool linked() { return find(*editor, "OpenAI").findColour(juce::TextButton::textColourOffId) == accent; }
    size_t requests() {
        std::lock_guard guard(sending);
        return sent.size();
    }
    std::string lastKey() {
        std::lock_guard guard(sending);
        return sent.empty() ? std::string{} : sent.back();
    }
    void generate() {
        press(*editor, "Generate");
        until([&] { return !p.running && !p.completed; });
    }
};
} // namespace

TEST_CASE("Only the paid-key helper reads the OpenAI key, so no case spends on a name pattern alone", "[account]") {
    const auto needle = juce::String("OPENAI_API") + "_KEY";
    int read = 0;
    for (auto* folder : {"tests", "studies"})
        for (const auto& entry :
             juce::RangedDirectoryIterator(juce::File(AB_SOURCE_DIR).getChildFile(folder), false, "*.cpp;*.h")) {
            const auto file = entry.getFile();
            ++read;
            if (file.getFileName() == "Paid.h")
                continue;
            INFO(file.getFileName() << " reads the OpenAI key from the environment itself. Call test::paidKey() in "
                                       "tests/Paid.h, which also asks for AFTERBAR_PAID=1.");
            CHECK_FALSE(file.loadFileAsString().contains(needle));
        }
    CHECK(read > 20);
}

TEST_CASE("Every account in the test binary starts with a vault that is not the system's", "[account]") {
    juce::ScopedJuceInitialiser_GUI gui;
    CHECK(Account::systemVault != &credential);
    Instance a;
    until([&] { return a.p.account->status().state == Account::State::none && a.topBar() == "Connect"; });
}

TEST_CASE("An editor opened where a key is saved shows connected with no click, asking only whether one exists",
          "[account]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Machine machine("sk-saved-test-key");
    Instance a;
    until([&] { return a.linked(); });
    CHECK(a.topBar() == "OpenAI");
    CHECK(machine.account->status().state == Account::State::saved);
    Instance first{Song{}};
    auto& start = find<juce::Component>(*first.editor, "First phrase");
    until([&] { return find(start, "Connect").getButtonText() == "OpenAI"; });
    CHECK(machine.calls() == std::vector{Credential::exists});
    CHECK_FALSE(machine.vault->onMessageThread);
    CHECK_FALSE(a.panel().isVisible());
}

TEST_CASE("The saved key is read on the first request, once, and a second instance sends it without another read",
          "[account]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Machine machine("sk-saved-test-key");
    Instance a, b;
    until([&] { return machine.account->status().state == Account::State::saved; });
    CHECK(machine.count(Credential::load) == 0);
    a.generate();
    CHECK(a.lastKey() == "sk-saved-test-key");
    CHECK(machine.count(Credential::load) == 1);
    CHECK_FALSE(machine.vault->onMessageThread);
    b.generate();
    CHECK(b.lastKey() == "sk-saved-test-key");
    a.generate();
    CHECK(a.requests() == 2);
    CHECK(machine.count(Credential::load) == 1);
    CHECK(machine.account->status().state == Account::State::ready);
    CHECK(machine.account->status().kept);
}

TEST_CASE("A processor constructed, played and recalled without an editor never touches the vault", "[account]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Machine machine("sk-saved-test-key");
    {
        Processor p;
        p.prepareToPlay(48000, 256);
        juce::AudioBuffer<float> audio(2, 256);
        audio.clear();
        juce::MidiBuffer midi;
        p.processBlock(audio, midi);
        p.book.restore(exampleSong());
        juce::MemoryBlock state;
        p.getStateInformation(state);
        Processor q;
        q.setStateInformation(state.getData(), int(state.getSize()));
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    CHECK(machine.calls().empty());
    CHECK(machine.account->status().state == Account::State::unknown);
}

TEST_CASE("Remove key deletes the saved key and every open editor shows Connect", "[account]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Machine machine("sk-saved-test-key");
    Instance a, b;
    until([&] { return a.linked() && b.linked() && !machine.account->status().busy; });
    press(*a.editor, "OpenAI");
    auto& sheet = a.sheet();
    REQUIRE(sheet.isVisible());
    CHECK_FALSE(find<juce::TextEditor>(sheet, "API key").isVisible());
    press(sheet, "Remove key");
    CHECK(sheet.getDescription().contains("Removes the key"));
    CHECK(machine.saved());
    press(sheet, "Remove key");
    until([&] { return !a.panel().isVisible(); });
    CHECK_FALSE(machine.saved());
    CHECK(machine.count(Credential::forget) == 1);
    until([&] { return a.topBar() == "Connect" && b.topBar() == "Connect"; });
    CHECK(a.editor->getDescription().contains("Key removed"));
    b.generate();
    CHECK(b.panel().isVisible());
    CHECK(find<juce::Component>(b.panel(), "Account").isVisible());
    CHECK(b.requests() == 0);
}

TEST_CASE("Remove key in another plug-in format reaches this one at its next request, which reads no key",
          "[account]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Machine machine("sk-saved-test-key");
    Account other;
    other.setVault(machine.store());
    Instance a;
    until([&] { return a.linked() && !machine.account->status().busy; });
    a.generate();
    CHECK(a.lastKey() == "sk-saved-test-key");
    CHECK(other.key() == "sk-saved-test-key");
    REQUIRE(machine.count(Credential::load) == 2);
    a.generate();
    CHECK(a.requests() == 2);
    CHECK(machine.count(Credential::load) == 2);
    other.remove().get();
    CHECK_FALSE(machine.saved());
    a.generate();
    CHECK(a.requests() == 2);
    CHECK(a.sheet().isVisible());
    CHECK(find<juce::TextEditor>(a.sheet(), "API key").isVisible());
    CHECK(machine.count(Credential::load) == 2);
    CHECK(machine.account->status().state == Account::State::none);
    until([&] { return a.topBar() == "Connect"; });
    CHECK_FALSE(machine.vault->onMessageThread);
}

TEST_CASE("A saved key removed elsewhere before the first request reads as no key", "[account]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Machine machine("sk-saved-test-key");
    Account other;
    other.setVault(machine.store());
    Instance a;
    until([&] { return a.linked() && !machine.account->status().busy; });
    other.remove().get();
    a.generate();
    CHECK(a.requests() == 0);
    CHECK(machine.account->status().state == Account::State::none);
    CHECK_FALSE(machine.account->status().canSend());
    until([&] { return a.topBar() == "Connect"; });
}

TEST_CASE("A key kept in the vault is still sent when the vault cannot be asked whether it is there", "[account]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Machine machine("sk-saved-test-key");
    Instance a;
    until([&] { return a.linked() && !machine.account->status().busy; });
    a.generate();
    REQUIRE(a.lastKey() == "sk-saved-test-key");
    {
        std::lock_guard guard(machine.vault->lock);
        machine.vault->lookFailure = "Keychain is locked.";
    }
    a.generate();
    CHECK(a.requests() == 2);
    CHECK(a.lastKey() == "sk-saved-test-key");
    CHECK(machine.account->status().state == Account::State::ready);
}

TEST_CASE("A key connected with Keep in Keychain off is not written and leaves the saved one as it was", "[account]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Machine machine("sk-saved-test-key");
    Instance a;
    until([&] { return a.linked() && !machine.account->status().busy; });
    press(*a.editor, "OpenAI");
    auto& sheet = a.sheet();
    press(sheet, "Replace key");
    auto& field = find<juce::TextEditor>(sheet, "API key");
    REQUIRE(field.isVisible());
    CHECK(field.getPasswordCharacter() != 0);
    auto& keep = find(sheet, "Keep key");
    CHECK(keep.getToggleState());
    CHECK(keep.getButtonText() == "Keep in " + juce::String(vaultName));
    field.setText("sk-session-test-key", false);
    keep.setToggleState(false, juce::sendNotificationSync);
    press(sheet, "Connect");
    CHECK_FALSE(a.panel().isVisible());
    CHECK(field.getText().isEmpty());
    CHECK(machine.saved() == "sk-saved-test-key");
    CHECK(machine.calls() == std::vector{Credential::exists});
    const auto status = machine.account->status();
    CHECK(status.state == Account::State::ready);
    CHECK_FALSE(status.kept);
    a.generate();
    CHECK(a.lastKey() == "sk-session-test-key");
    // A key held for the session is this binary's own: no request asks the vault after it.
    CHECK(machine.calls() == std::vector{Credential::exists});
    CHECK(machine.saved() == "sk-saved-test-key");
}

TEST_CASE("Connect with Keep on writes off the message thread, Return submits and a malformed key writes nothing",
          "[account]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Machine machine;
    Instance a;
    until([&] { return a.topBar() == "Connect"; });
    press(*a.editor, "OpenAI");
    auto& sheet = a.sheet();
    auto& field = find<juce::TextEditor>(sheet, "API key");
    field.setText("sk-bad!", false);
    CHECK(field.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    until([&] { return sheet.getDescription().contains("Enter an OpenAI API key"); });
    CHECK(machine.count(Credential::save) == 0);
    field.setText("sk-kept-test-key", false);
    CHECK(field.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    until([&] { return !a.panel().isVisible(); });
    CHECK(machine.saved() == "sk-kept-test-key");
    CHECK_FALSE(machine.vault->onMessageThread);
    CHECK(field.getText().isEmpty());
    CHECK(a.topBar() == "OpenAI");
    CHECK(machine.account->status().kept);
}

TEST_CASE("A vault failure opens the sheet with its reason, and no reason shows the key", "[account]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Machine machine("sk-saved-test-key");
    Instance a;
    until([&] { return a.linked() && !machine.account->status().busy; });
    machine.fail("Could not reach Keychain (-128). Allow access when asked, or untick Keep in Keychain.");
    a.generate();
    auto& sheet = a.sheet();
    CHECK(sheet.isVisible());
    CHECK(sheet.getDescription().contains("Could not reach Keychain (-128)"));
    CHECK(a.editor->getDescription().contains("Could not reach Keychain (-128)"));
    CHECK(a.requests() == 0);
    CHECK(a.topBar() == "Connect");
    CHECK(find<juce::TextEditor>(sheet, "API key").isVisible());
    const std::string typed = "sk-echoed-test-key";
    machine.fail("Keychain refused " + typed);
    find<juce::TextEditor>(sheet, "API key").setText(typed, false);
    press(sheet, "Connect");
    until([&] { return find(sheet, "Connect").isEnabled(); });
    CHECK(sheet.isVisible());
    CHECK(sheet.getDescription().contains("Could not save the key"));
    for (auto* c : {&sheet, static_cast<juce::Component*>(a.editor.get())})
        CHECK_FALSE(c->getDescription().contains(typed));
    CHECK(machine.saved() == "sk-saved-test-key");
}

TEST_CASE("The account sheet opened while the vault is still being asked takes a key at once", "[account]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Machine machine;
    std::unique_lock held(machine.vault->lock);
    Instance a;
    press(*a.editor, "OpenAI");
    auto& sheet = a.sheet();
    auto& field = find<juce::TextEditor>(sheet, "API key");
    CHECK(machine.account->status().busy);
    CHECK(field.isVisible());
    CHECK(field.isEnabled());
    CHECK(find(sheet, "Connect").isEnabled());
    CHECK(sheet.getDescription().isEmpty());
    field.setText("sk-typed-test-key", false);
    held.unlock();
    until([&] { return machine.account->status().state == Account::State::none && !machine.account->status().busy; });
    CHECK(field.isEnabled());
    CHECK(field.getText() == "sk-typed-test-key");
    press(sheet, "Connect");
    until([&] { return !a.panel().isVisible(); });
    CHECK(machine.saved() == "sk-typed-test-key");
}

TEST_CASE("The account's answer arriving while a field is being typed in leaves the typing", "[account]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Machine machine("sk-saved-test-key");
    std::unique_lock held(machine.vault->lock);
    Instance a;
    REQUIRE(a.p.book.get().grid.bpm != 75);
    // The field reports its text on the next turn of the message loop. The vault answers before that turn.
    find<juce::TextEditor>(*a.editor, "Tempo").setText("75");
    held.unlock();
    while (machine.account->status().busy)
        juce::Thread::sleep(1);
    dynamic_cast<juce::Timer&>(*a.editor).timerCallback();
    CHECK(a.linked());
    until([&] { return a.p.book.get().grid.bpm == 75; });
}

TEST_CASE("A vault that could not be asked when the editor opened is asked again when the sheet opens", "[account]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Machine machine("sk-saved-test-key");
    {
        std::lock_guard guard(machine.vault->lock);
        machine.vault->lookFailure = "Could not reach the keyring.";
    }
    Instance a;
    until([&] { return machine.account->status().state == Account::State::failed && a.topBar() == "Connect"; });
    {
        std::lock_guard guard(machine.vault->lock);
        machine.vault->lookFailure.clear();
    }
    press(*a.editor, "Generate");
    REQUIRE(a.sheet().isVisible());
    until([&] { return a.linked() && !find<juce::TextEditor>(a.sheet(), "API key").isVisible(); });
    CHECK(machine.count(Credential::load) == 0);
}

TEST_CASE("Remove key forgets the key here even when the vault cannot delete it", "[account]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Machine machine("sk-saved-test-key");
    Instance a;
    until([&] { return a.linked() && !machine.account->status().busy; });
    a.generate();
    REQUIRE(a.lastKey() == "sk-saved-test-key");
    {
        std::lock_guard guard(machine.vault->lock);
        machine.vault->forgetFailure = "Could not reach Keychain (-25308).";
    }
    press(*a.editor, "OpenAI");
    auto& sheet = a.sheet();
    press(sheet, "Remove key");
    press(sheet, "Remove key");
    until([&] { return sheet.getDescription().contains("Could not reach Keychain (-25308)"); });
    CHECK(sheet.isVisible());
    CHECK(machine.saved());
    CHECK(machine.account->status().state == Account::State::unknown);
    // The saved key is still in the vault, so the next request reads it there: no copy stayed in memory.
    const int loads = machine.count(Credential::load);
    CHECK(machine.account->key() == "sk-saved-test-key");
    CHECK(machine.count(Credential::load) == loads + 1);
}

TEST_CASE("A request cancelled while its key is being read sends nothing, names no charge and opens no sheet",
          "[account]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Machine machine("sk-saved-test-key");
    Instance a;
    until([&] { return a.linked() && !machine.account->status().busy; });
    {
        // The vault's answer waits, as it does while the system asks the player for access.
        std::unique_lock held(machine.vault->lock);
        press(*a.editor, "Generate");
        REQUIRE(a.p.running);
        press(*a.editor, "Generate");
        CHECK(a.editor->getDescription() == "Cancelling.");
        until([&] { return !a.p.running && !a.p.completed; });
        machine.vault->failure = "Could not reach Keychain (-128).";
    }
    until([&] { return !machine.account->status().busy; });
    CHECK(a.editor->getDescription() == "Cancelled.");
    CHECK_FALSE(a.panel().isVisible());
    CHECK(a.requests() == 0);
}

TEST_CASE("The account sheet stays while a key is being saved, and closes when it is", "[account]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Machine machine;
    Instance a;
    until([&] { return a.topBar() == "Connect"; });
    press(*a.editor, "OpenAI");
    auto& sheet = a.sheet();
    auto& field = find<juce::TextEditor>(sheet, "API key");
    field.setText("sk-kept-test-key", false);
    {
        std::unique_lock held(machine.vault->lock);
        press(sheet, "Connect");
        CHECK(a.panel().keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
        field.onEscapeKey();
        find(sheet, "Cancel").onClick();
        CHECK(sheet.isVisible());
    }
    until([&] { return !a.panel().isVisible(); });
    CHECK(a.editor->getDescription().contains("Key saved"));
    CHECK(machine.saved() == "sk-kept-test-key");
}

TEST_CASE("Neither the project nor the host session ever holds the key", "[account]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Machine machine;
    Processor p;
    p.book.restore(exampleSong());
    auto holds = [&](const std::string& key) {
        juce::MemoryBlock state;
        p.getStateInformation(state);
        const std::string_view bytes(static_cast<const char*>(state.getData()), state.getSize());
        const auto project = saveSong(p.book.get());
        return bytes.find(key) != std::string_view::npos ||
               std::string_view(reinterpret_cast<const char*>(project.data()), project.size()).find(key) !=
                   std::string_view::npos;
    };
    p.account->connect("sk-session-state-key", false).get();
    CHECK_FALSE(holds("sk-session-state-key"));
    p.account->connect("sk-kept-state-key", true).get();
    CHECK(machine.saved() == "sk-kept-state-key");
    CHECK_FALSE(holds("sk-kept-state-key"));
}

#if defined(__APPLE__)
// Run by hand on a Mac: it makes and deletes its own Keychain item, never Afterbar's.
TEST_CASE("Asking Keychain whether a key is saved reads attributes only and raises no prompt", "[.keychain]") {
    const auto id = juce::Uuid().toString().toStdString();
    const std::string service = "com.humanbeingaudio.research.afterbar.keychain-test." + id;
    const std::string secret = "sk-throwaway-" + id;
    auto security = [](juce::StringArray args) {
        args.insert(0, "/usr/bin/security");
        juce::ChildProcess tool;
        REQUIRE(tool.start(args));
        REQUIRE(tool.waitForProcessToFinish(10000));
        return tool.getExitCode();
    };
    CHECK(keychainItem(service, Credential::exists, {}).empty());
    // Written by another program, as the Afterbar app's key is to Live: reading its data would ask the player.
    REQUIRE(security({"add-generic-password", "-s", service, "-a", "OpenAI API key", "-l", "Afterbar keychain test",
                      "-w", secret}) == 0);
    const auto start = std::chrono::steady_clock::now();
    const auto found = keychainItem(service, Credential::exists, {});
    const auto took = std::chrono::steady_clock::now() - start;
    CHECK(security({"delete-generic-password", "-s", service, "-a", "OpenAI API key"}) == 0);
    CHECK(found == "saved");
    CHECK(took < std::chrono::seconds(2));
    CHECK(keychainItem(service, Credential::exists, {}).empty());
    REQUIRE(keychainItem(service, Credential::save, secret) == secret);
    CHECK(keychainItem(service, Credential::exists, {}) == "saved");
    const bool read = keychainItem(service, Credential::load, {}) == secret;
    CHECK(read);
    CHECK(keychainItem(service, Credential::forget, {}).empty());
    CHECK(keychainItem(service, Credential::exists, {}).empty());
    CHECK(keychainItem(service, Credential::forget, {}).empty());
}
#endif

// What the status line says when a request ends: what happened and, after a failure, the one thing to do next.
static void oneVoice(const juce::String& said) {
    INFO(said);
    CHECK(said.isNotEmpty());
    CHECK_FALSE(said.startsWith("Afterbar"));
    CHECK_FALSE(said.containsChar('!'));
    CHECK(said.endsWithChar('.'));
}

TEST_CASE("Every way a request ends reads in one voice, and a failure names the one thing to do next",
          "[account][voice]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song song;
    song.bars = 1;
    song.lane().a = std::make_shared<Clip>(Clip{song.grid, 1, {{0, 41, 480, 98}}});
    SECTION("A take written names the take, its length and its price") {
        Machine machine("sk-saved-test-key");
        Instance a{song};
        a.p.services.request = [](auto&, auto&, std::stop_token) -> std::string {
            return R"({"status":"completed","usage":{"input_tokens":580,"input_tokens_details":{"cached_tokens":0,"cache_write_tokens":0},"output_tokens":96},"output":[{"type":"message","content":[{"type":"output_text","text":"{\"parts\":[{\"track\":2,\"title\":\"Answer\",\"idea\":\"Carry\",\"bars\":[[4,53,480,96]]}]}"}]}]})";
        };
        a.generate();
        oneVoice(a.editor->getDescription());
        CHECK(a.editor->getDescription().startsWith("Take 01 written, 1 bar, $0."));
    }
    SECTION("No key opens the account sheet") {
        Instance a{song};
        until([&] { return a.p.account->status().state == Account::State::none; });
        press(*a.editor, "Generate");
        CHECK(a.editor->getDescription() == "No key saved. Connect to OpenAI.");
        CHECK(a.sheet().isVisible());
    }
    SECTION("A vault that cannot be read") {
        Machine machine("sk-saved-test-key");
        Instance a{song};
        until([&] { return a.linked() && !machine.account->status().busy; });
        machine.fail("Could not reach Keychain (-128). Allow access when asked, or untick Keep in Keychain.");
        a.generate();
        oneVoice(a.editor->getDescription());
    }
    SECTION("A failed request, a refusal and an incomplete answer") {
        Machine machine("sk-saved-test-key");
        Instance a{song};
        for (const char* answer :
             {"", R"({"status":"completed","output":[{"type":"message","content":[{"type":"refusal"}]}]})",
              R"({"status":"incomplete","output":[]})"}) {
            a.p.services.request = [answer](auto&, auto&, std::stop_token) -> std::string {
                if (!*answer)
                    checkResponse(500, 0);
                return answer;
            };
            a.generate();
            const auto said = a.editor->getDescription();
            oneVoice(said);
            CHECK(said.endsWith("enerate again."));
        }
    }
    SECTION("A cancelled request") {
        Machine machine("sk-saved-test-key");
        Instance a{song};
        a.p.services.request = [](auto&, auto&, std::stop_token stop) -> std::string {
            std::condition_variable_any gate;
            std::mutex mutex;
            std::unique_lock lock(mutex);
            gate.wait(lock, stop, [] { return false; });
            throw std::runtime_error("Stopped");
        };
        press(*a.editor, "Generate");
        until([&] { return a.p.running && a.p.running->stage != Stage::preparing; });
        press(*a.editor, "Generate");
        oneVoice(a.editor->getDescription());
        until([&] { return !a.p.running && !a.p.completed; });
        CHECK(a.editor->getDescription() == "Cancelled. Charges may still apply.");
    }
}

TEST_CASE("Screenshots: the account sheet", "[.shots]") {
    Machine machine;
    test::Shots s("account");
    s.click("Skip to editor", s.find("First phrase"));
    s.click("Load example");
    auto* sheet = s.find("Account", s.find("Panel"));
    REQUIRE(sheet);
    s.click("OpenAI");
    s.shot("not connected");
    auto& field = find<juce::TextEditor>(*sheet, "API key");
    field.setText("sk-screenshot-kept-key", false);
    s.click("Connect", sheet);
    until([&] { return !s.find("Panel")->isVisible(); });
    s.shot("connected top bar");
    s.click("OpenAI");
    s.shot("connected kept");
    s.click("Remove key", sheet);
    s.shot("remove confirm");
    s.click("Replace key", sheet);
    field.setText("sk-screenshot-session-key", false);
    find(*sheet, "Keep key").setToggleState(false, juce::sendNotificationSync);
    s.shot("replace key");
    s.click("Connect", sheet);
    s.click("OpenAI");
    s.shot("connected session");
    s.click("Done", sheet);
    machine.account->reset();
    machine.account->setVault([](Credential action, const std::string&) -> std::string {
        if (action == Credential::exists)
            return "saved";
        throw std::runtime_error("Could not reach Keychain (-128). Allow access when asked, or untick Keep in "
                                 "Keychain.");
    });
    s.editor.reset();
    s.editor.reset(s.processor.createEditor());
    until([&] { return machine.account->status().state == Account::State::saved; });
    s.processor.services.request = [](auto&, auto&, std::stop_token) -> std::string { return {}; };
    s.click("Generate");
    until([&] { return !s.processor.running && s.find("Panel")->isVisible(); });
    s.shot("failed");
}
