// SPDX-License-Identifier: GPL-3.0-or-later
// The save conversation of hba/host/preset_save.h on screen, the same in every product.
// The name is typed into a JUCE dialog because text entry inside a plug-in's own view is unreliable in some hosts.
#pragma once

#include <hba/host/preset_save.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace hba::host {

// What the dialogs say: a save's words unless a rename or an import gives its own.
struct PresetDialogWords {
    const char* title = "Save preset";
    const char* action = "Save";
    const char* failed = "Preset not saved";
    const char* replacing = ""; // after "A preset named "X" already exists."
};

// Owned by the product's editor model (and, for renaming and importing, by the editor): closing the editor closes the
// dialog and drops any answer still to come.
class PresetSaveDialog {
  public:
    using Words = PresetDialogWords;

    PresetSaveDialog() = default;
    ~PresetSaveDialog() {
        *alive_ = false;
        if (window_ != nullptr)
            window_->exitModalState(0);
    }
    PresetSaveDialog(const PresetSaveDialog&) = delete;
    PresetSaveDialog& operator=(const PresetSaveDialog&) = delete;

    // Asks for a name (starting from `suggested`) and saves it with `write`, which writes into the product's
    // preset folder through writeUserPreset. `over` is the component the dialogs are centred on, if any.
    // `finished` is called once the conversation is over, however it ended. False, and nothing asked, while
    // another conversation is open (its window comes to the front).
    bool open(const std::string& suggested, PresetSaveFlow::Write write, juce::Component* over = nullptr,
              Words words = {}, std::function<void()> finished = {}) {
        if (!begin(std::move(write), over, words, std::move(finished)))
            return false;
        flow_->start(suggested);
        settle();
        return true;
    }

    // Writes under `name` at once, and asks only if it clashes or cannot be used.
    bool openWith(const std::string& name, PresetSaveFlow::Write write, juce::Component* over, Words words,
                  std::function<void()> finished = {}) {
        if (!begin(std::move(write), over, words, std::move(finished)))
            return false;
        flow_->startWith(name);
        settle();
        return true;
    }

    [[nodiscard]] bool isOpen() const noexcept { return flow_ && flow_->step() != PresetSaveFlow::Step::idle; }

  private:
    bool begin(PresetSaveFlow::Write write, juce::Component* over, Words words, std::function<void()> finished) {
        if (flow_ && flow_->step() != PresetSaveFlow::Step::idle) {
            if (window_ != nullptr)
                window_->toFront(true);
            return false;
        }
        over_ = over;
        words_ = words;
        finished_ = std::move(finished);
        flow_.emplace(PresetSaveFlow::Prompts{[this](const std::string& name) { askName(name); },
                                              [this](const std::string& name) { askReplace(name); },
                                              [this](const std::string& message) { showError(message); }},
                      std::move(write));
        return true;
    }

    void askName(const std::string& name) {
        auto window = makeWindow(juce::String::fromUTF8(words_.title), {}, juce::MessageBoxIconType::NoIcon);
        window->addTextEditor("name", juce::String::fromUTF8(name.c_str()));
        window->addButton(juce::String::fromUTF8(words_.action), 1, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        show(std::move(window), [this](int choice) {
            if (choice == 1 && window_ != nullptr)
                flow_->named(window_->getTextEditorContents("name").toStdString());
            else
                flow_->cancel();
        });
    }

    void askReplace(const std::string& name) {
        auto window = makeWindow("Replace preset?",
                                 "A preset named \"" + juce::String::fromUTF8(name.c_str()) + "\" already exists." +
                                     juce::String::fromUTF8(words_.replacing),
                                 juce::MessageBoxIconType::QuestionIcon);
        window->addButton("Replace", 1);
        window->addButton("Rename", 2, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        show(std::move(window), [this](int choice) {
            if (choice == 1)
                flow_->replace();
            else if (choice == 2)
                flow_->rename();
            else
                flow_->cancel();
        });
    }

    void showError(const std::string& message) {
        auto window = makeWindow(juce::String::fromUTF8(words_.failed), juce::String::fromUTF8(message.c_str()),
                                 juce::MessageBoxIconType::WarningIcon);
        window->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey),
                          juce::KeyPress(juce::KeyPress::escapeKey));
        show(std::move(window), [this](int) { flow_->dismissError(); });
    }

    std::unique_ptr<juce::AlertWindow> makeWindow(const juce::String& title, const juce::String& message,
                                                  juce::MessageBoxIconType icon) {
        return std::make_unique<juce::AlertWindow>(title, message, icon, over_);
    }

    // The window a choice came from is kept until the next one replaces it: it is still on the call stack.
    template <typename Answer> void show(std::unique_ptr<juce::AlertWindow> window, Answer answer) {
        retired_ = std::move(window_);
        window_ = std::move(window);
        std::weak_ptr<bool> guard = alive_;
        auto* shown = window_.get();
        window_->enterModalState(true, juce::ModalCallbackFunction::create([this, guard, shown, answer](int choice) {
                                     const auto alive = guard.lock();
                                     if (!alive || !*alive || window_.get() != shown || !flow_)
                                         return;
                                     shown->setVisible(false); // a dismissed AlertWindow stays on screen
                                     answer(choice);
                                     settle();
                                 }));
    }

    void settle() {
        if (!flow_ || flow_->step() != PresetSaveFlow::Step::idle || !finished_)
            return;
        auto finished = std::move(finished_);
        finished_ = {};
        finished(); // may start the next conversation
    }

    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
    std::function<void()> finished_;
    std::optional<PresetSaveFlow> flow_;
    std::unique_ptr<juce::AlertWindow> window_;
    std::unique_ptr<juce::AlertWindow> retired_;
    juce::Component* over_ = nullptr;
    Words words_;
};

} // namespace hba::host
