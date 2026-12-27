// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Sheet.h"
#include "Tick.h"
#include <atomic>
#include <future>
#include <mutex>

namespace afterbar {
// The OpenAI key, one per process: every Afterbar in a host holds the same Account through juce::SharedResourcePointer,
// so a key connected or removed in one instance reaches them all. Another plug-in format in the same host is another
// binary with its own account, so a key kept in the vault is asked after before each request. Vault calls block,
// sometimes on a system prompt, so they run on the account's own worker and never on the message thread.
class Account {
  public:
    using Vault = std::function<std::string(Credential, const std::string&)>;
    enum class State { unknown, none, saved, ready, failed };
    struct Status {
        State state = State::unknown;
        // saved and ready: the key is in the vault. failed: the vault holds a key that could not be read.
        bool kept = false;
        // busy: a vault call is in flight. changing: one of them reads, writes or deletes the key. The other kind only
        // asks whether a key is saved, and the sheet takes a key meanwhile.
        bool busy = false, changing = false;
        juce::String reason;
        bool connected() const { return state != State::none && state != State::failed; }
        bool canSend() const { return connected() || (state == State::failed && kept); }
        static Status of(State to, bool inVault = false, juce::String why = {}) {
            Status s;
            s.state = to;
            s.kept = inVault;
            s.reason = std::move(why);
            return s;
        }
    };
    // Every account starts with this vault. The test binary replaces it before its first test, so no test can reach
    // the system's.
    static inline std::string (*systemVault)(Credential, const std::string&) = credential;

  private:
    mutable std::mutex lock;
    Status current;
    std::string secret;
    Vault vault;
    bool looking = false;
    int calls = 0, checks = 0;
    std::atomic<int> changes{0};
    Services worker;

    // The caller holds the lock. The vault is the one set when the call was asked for.
    template <class Job> auto call(Job job, int Account::* count = &Account::calls) {
        ++(this->*count);
        ++changes;
        return worker.run([this, count, job = std::move(job), store = vault]() mutable {
            struct Done {
                Account& account;
                int Account::* count;
                ~Done() {
                    std::lock_guard guard(account.lock);
                    --(account.*count);
                    ++account.changes;
                }
            } done{*this, count};
            return job(store);
        });
    }
    template <class Change> void settle(Change change) {
        std::lock_guard guard(lock);
        change();
        ++changes;
    }

  public:
    Account() : vault(systemVault) {}
    ~Account() { worker.finish(); }
    Account(const Account&) = delete;
    Account& operator=(const Account&) = delete;

    Status status() const {
        std::lock_guard guard(lock);
        auto now = current;
        now.changing = calls > 0;
        now.busy = now.changing || checks > 0;
        return now;
    }
    int revision() const { return changes.load(); }
    void setVault(Vault store) {
        std::lock_guard guard(lock);
        vault = std::move(store);
    }
    void reset() {
        std::lock_guard guard(lock);
        current = {};
        secret.clear();
        vault = systemVault;
        looking = false;
        ++changes;
    }
    // Asks the vault whether a key is saved, from the item's attributes alone. Editors ask when they open; processors
    // never do, because hosts and validators construct them to scan.
    void look() {
        std::lock_guard guard(lock);
        if (looking || current.state == State::saved || current.state == State::ready ||
            (current.state == State::failed && current.kept))
            return;
        looking = true;
        call(
            [this](const Vault& store) {
                Status found;
                try {
                    const bool saved = !store(Credential::exists, {}).empty();
                    found = Status::of(saved ? State::saved : State::none, saved);
                } catch (const std::exception& e) {
                    found = Status::of(State::failed, false, juce::String::fromUTF8(e.what()));
                }
                settle([&] {
                    looking = false;
                    if (current.state != State::ready)
                        current = found;
                });
            },
            &Account::checks);
    }
    // A key the player typed: written to the vault when kept, otherwise held for this process only, leaving any saved
    // key as it is.
    std::future<void> connect(std::string typed, bool keep) {
        checkRequest(typed, {});
        std::lock_guard guard(lock);
        if (!keep) {
            current = Status::of(State::ready);
            secret = std::move(typed);
            ++changes;
            std::promise<void> done;
            done.set_value();
            return done.get_future();
        }
        return call([this, typed = std::move(typed)](const Vault& store) {
            try {
                store(Credential::save, typed);
            } catch (const std::exception& e) {
                const std::string why = e.what();
                throw std::runtime_error(why.find(typed) == std::string::npos
                                             ? why
                                             : "Could not save the key in " + std::string(vaultName) + ".");
            }
            settle([&] {
                current = Status::of(State::ready, true);
                secret = typed;
            });
        });
    }
    // Forgets the key in every instance at once, then deletes the saved one. A read under way when Remove was pressed
    // may bring the key back, so it is forgotten again once the vault has answered. Where the vault could not delete,
    // the saved key may remain: the next look or request asks.
    std::future<void> remove() {
        std::lock_guard guard(lock);
        current = Status::of(State::none);
        secret.clear();
        return call([this](const Vault& store) {
            std::exception_ptr failed;
            try {
                store(Credential::forget, {});
            } catch (...) {
                failed = std::current_exception();
            }
            settle([&] {
                current = failed ? Status{} : Status::of(State::none);
                secret.clear();
            });
            if (failed)
                std::rethrow_exception(failed);
        });
    }
    // The key for a request, called on the request's worker. The first request in the process reads the saved key,
    // which can wait on the system's prompt: a request that is stopped meanwhile leaves the read to finish alone. Later
    // ones ask from the item's attributes whether it is still saved, and forget it when another format removed it.
    std::string key(std::stop_token stop = {}) {
        std::future<std::string> read;
        {
            std::lock_guard guard(lock);
            if (current.state == State::ready && !current.kept)
                return secret;
            const auto count = current.state == State::ready ? &Account::checks : &Account::calls;
            read = call(
                [this](const Vault& store) {
                    State was;
                    {
                        std::lock_guard again(lock);
                        if (current.state == State::ready && !current.kept)
                            return secret;
                        if (!current.canSend())
                            throw std::runtime_error("No key saved. Connect to OpenAI.");
                        was = current.state;
                    }
                    if (was == State::ready) {
                        // A vault that cannot be asked is no sign the key was removed.
                        bool gone = false;
                        try {
                            gone = store(Credential::exists, {}).empty();
                        } catch (const std::exception&) {
                        }
                        std::lock_guard again(lock);
                        if (current.state == State::ready && !(gone && current.kept))
                            return secret;
                        if (current.state == State::ready) {
                            current = Status::of(State::none);
                            secret.clear();
                        }
                        throw std::runtime_error("No key saved. Connect to OpenAI.");
                    }
                    std::string value, why;
                    bool saved = true;
                    try {
                        if (was == State::unknown)
                            saved = !store(Credential::exists, {}).empty();
                        if (saved) {
                            value = store(Credential::load, {});
                            checkRequest(value, {});
                        }
                    } catch (const std::exception& e) {
                        why = value.empty() ? e.what()
                                            : "The key in " + std::string(vaultName) + " is not an OpenAI API key.";
                    }
                    // Another plug-in format may have removed it since this account last looked.
                    if (saved && value.empty()) {
                        try {
                            saved = !store(Credential::exists, {}).empty();
                        } catch (const std::exception&) {
                        }
                    }
                    std::lock_guard again(lock);
                    ++changes;
                    if (!saved) {
                        if (current.state != State::ready)
                            current = Status::of(State::none);
                        throw std::runtime_error("No key saved. Connect to OpenAI.");
                    }
                    if (!why.empty()) {
                        current = Status::of(State::failed, true, juce::String::fromUTF8(why.c_str()));
                        throw std::runtime_error(why);
                    }
                    if (current.state != State::ready) {
                        current = Status::of(State::ready, true);
                        secret = std::move(value);
                    }
                    return secret;
                },
                count);
        }
        while (read.wait_for(std::chrono::milliseconds(20)) != std::future_status::ready)
            if (stop.stop_requested())
                throw std::runtime_error("Cancelled.");
        return read.get();
    }
};

// The account sheet: the key field, Keep in the vault and Connect; once connected, where the key is
// kept, Replace key and Remove key.
class AccountSheet final : public juce::Component {
    using String = juce::String;
    enum class Job { connect, remove };
    Account& account;
    juce::TextEditor field;
    Tick keep;
    juce::TextButton cancel, connect, replace, remove, done;
    std::future<void> pending;
    Job job{};
    bool keeping = true, replacing = false, confirming = false, alarm = false;
    String error, message;
    int seen = -1;

    template <class C> C& place(C& c, String id, String text = {}) {
        addChildComponent(c);
        c.setComponentID(id);
        c.setName(id);
        c.setTitle(text.isEmpty() ? id : text);
        if constexpr (std::is_base_of_v<juce::Button, C>) {
            c.setButtonText(text.isEmpty() ? id : text);
            c.setMouseCursor(juce::MouseCursor::PointingHandCursor);
        }
        return c;
    }
    static void relabel(juce::Button& b, String text) {
        b.setButtonText(text);
        b.setTitle(text);
    }
    bool typing() const {
        const auto s = account.status();
        return replacing || !s.connected() || s.state == Account::State::unknown;
    }
    void fail(String text) {
        error = std::move(text);
        update();
    }
    void submit() {
        if (pending.valid() || !connect.isVisible() || !connect.isEnabled())
            return;
        try {
            keeping = keep.getToggleState();
            job = Job::connect;
            error.clear();
            pending = account.connect(field.getText().trim().toStdString(), keeping);
        } catch (const std::exception& e) {
            fail(e.what());
            return;
        }
        if (pending.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
            finish();
        else
            update();
    }
    void finish() {
        try {
            pending.get();
            const String said = job == Job::remove ? "Key removed from Afterbar and " + String(vaultName) + "."
                                : keeping          ? "Connected. Key saved in " + String(vaultName) + "."
                                                   : String("Connected for this session only.");
            field.setText({}, false);
            replacing = false;
            close();
            told(said);
        } catch (const std::exception& e) {
            fail(e.what());
            // Waiting disabled the field, which gave its focus away.
            if (isShowing())
                focus();
        }
        update();
    }
    void update() {
        const auto s = account.status();
        const bool entry = typing(), waiting = s.changing || pending.valid(), switched = entry != field.isVisible();
        setBounds(getBounds().withSizeKeepingCentre(584, entry ? 257 : 207));
        for (auto* c : std::initializer_list<juce::Component*>{&field, &keep, &cancel, &connect})
            c->setVisible(entry);
        for (auto* c : {&replace, &remove, &done})
            c->setVisible(!entry);
        for (auto* c : std::initializer_list<juce::Component*>{&field, &keep, &connect, &replace, &remove})
            c->setEnabled(!waiting);
        alarm = error.isNotEmpty() || (!waiting && s.state == Account::State::failed);
        message = error.isNotEmpty()                  ? error
                  : waiting                           ? "Waiting for " + String(vaultName) + "..."
                  : s.state == Account::State::failed ? s.reason
                                                      : String{};
        setDescription(message);
        if (switched && isShowing())
            focus();
        repaint();
    }

  public:
    std::function<void()> close;
    std::function<void(String)> told;
    explicit AccountSheet(Account& owner) : account(owner) {
        place(field, "API key", "OpenAI API key").setBounds(30, 106, 524, 42);
        field.setFont(font(16));
        field.setIndents(12, 12);
        field.setPasswordCharacter(0x2022);
        field.setTextToShowWhenEmpty("Paste an OpenAI API key", muted);
        field.onReturnKey = [this] { submit(); };
        field.onEscapeKey = [this] { leave(); };
        place(keep, "Keep key", "Keep in " + String(vaultName)).setBounds(30, 196, 260, 34);
        place(cancel, "Cancel").setBounds(311, 196, 91, 34);
        cancel.onClick = [this] { leave(); };
        place(connect, "Connect").setBounds(410, 196, 144, 34);
        connect.onClick = [this] { submit(); };
        place(remove, "Remove key").setBounds(30, 146, 132, 34);
        remove.setColour(juce::TextButton::textColourOffId, hues[0]);
        remove.onClick = [this] {
            if (pending.valid())
                return;
            if (!confirming) {
                confirming = true;
                relabel(remove, "Confirm remove");
                fail("Removes the key from every open Afterbar and from " + String(vaultName) + ".");
                return;
            }
            job = Job::remove;
            error.clear();
            pending = account.remove();
            update();
        };
        place(replace, "Replace key").setBounds(271, 146, 131, 34);
        replace.onClick = [this] {
            replacing = true;
            confirming = false;
            relabel(remove, "Remove key");
            error.clear();
            update();
        };
        place(done, "Done").setBounds(410, 146, 144, 34);
        done.onClick = [this] { close(); };
        for (auto* b : {&connect, &done}) {
            b->setColour(juce::TextButton::buttonColourId, accent);
            b->setColour(juce::TextButton::textColourOffId, ground);
        }
    }
    void open() {
        reset();
        keep.setToggleState(true, juce::dontSendNotification);
        // A vault that could not be asked when the editor opened is asked again here, where its answer shows.
        if (const auto s = account.status();
            s.state == Account::State::unknown || (s.state == Account::State::failed && !s.kept))
            account.look();
        seen = account.revision();
        update();
    }
    // False while a key is being saved or removed: the sheet stays to show how that ended.
    bool leave() {
        if (pending.valid())
            return false;
        close();
        return true;
    }
    void reset() {
        field.setText({}, false);
        pending = {};
        replacing = confirming = false;
        relabel(remove, "Remove key");
        error.clear();
    }
    void focus() {
        if (field.isVisible())
            field.grabKeyboardFocus();
        else
            done.grabKeyboardFocus();
    }
    // Polled by the editor's timer: true when the account or this sheet's own request changed what it shows.
    bool collect() {
        bool changed = false;
        if (pending.valid() && pending.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            finish();
            changed = true;
        }
        if (const int now = account.revision(); now != seen) {
            seen = now;
            update();
            changed = true;
        }
        return changed;
    }
    void paint(juce::Graphics& g) override {
        const auto s = account.status();
        const bool entry = field.isVisible();
        const auto card = getLocalBounds().toFloat();
        g.setColour(panel);
        g.fillRoundedRectangle(card, 12);
        g.setColour(line.brighter(.18f));
        g.drawRoundedRectangle(card.reduced(.5f), 12, 1);
        g.setColour(accent);
        g.fillRoundedRectangle(31, 23, 34, 3, 1);
        if (entry) {
            headline(g, replacing ? "Replace key" : "Connect to OpenAI", {30, 33, 524, 36});
            heading(g, "OpenAI API key", {30, 82, 490, 20}, accent);
        } else {
            headline(g, "Connected to OpenAI", {30, 33, 524, 36});
            label(g,
                  s.kept ? "Key kept in " + String(vaultName) + "."
                         : String("Key kept for this session, in this plug-in format only."),
                  {30, 72, 524, 24}, 15, muted);
        }
        g.setColour(alarm ? hues[0] : muted);
        g.setFont(font(13));
        g.drawFittedText(message, 30, entry ? 154 : 104, 524, 34, juce::Justification::centredLeft, 2, .95f);
    }
};

// The account sheet in the editor's sheet frame, which has no Apply or Cancel of its own on this sheet.
class AccountPage final : public Sheet::Page {
  public:
    AccountSheet view;
    AccountPage(Sheet& frame, Account& account) : Page(frame), view(account) {
        view.setName("Account");
        view.setComponentID("Account");
        view.setBounds(304, 275, 584, 257);
        view.close = [this] { sheet.close(); };
        frame.add(*this);
    }
    juce::Component& body() override { return view; }
    void prepare(juce::TextButton& apply, juce::TextButton& cancel) override {
        apply.setVisible(false);
        cancel.setVisible(false);
        view.open();
    }
    void accept() override {}
    void escape() override { view.leave(); }
    bool focus() override {
        view.focus();
        return true;
    }
    void collect() override {
        if (view.collect())
            sheet.linked();
    }
    void closed(bool) override { view.reset(); }
};
} // namespace afterbar
