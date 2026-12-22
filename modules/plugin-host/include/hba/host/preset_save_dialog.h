// SPDX-License-Identifier: GPL-3.0-or-later
// The save conversation of hba/host/preset_save.h on screen, the same in every product.
#pragma once

#include <hba/host/preset_save.h>
#include <hba/host/studio_dialog.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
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

    // Asks for a name (starting from `suggested`) and saves it with `write`, which writes into the product's
    // preset folder through writeUserPreset. `over` is the editor the dialogs open over, in its look.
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

  private:
    bool begin(PresetSaveFlow::Write write, juce::Component* over, Words words, std::function<void()> finished) {
        if (flow_ && flow_->step() != PresetSaveFlow::Step::idle) {
            dialogs_.toFront();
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
        ask({juce::String::fromUTF8(words_.title),
             {},
             juce::String::fromUTF8(name.c_str()),
             {{juce::String::fromUTF8(words_.action), 1}, {"Cancel", 0}},
             1,
             0},
            [this](int choice, const juce::String& typed) {
                if (choice == 1)
                    flow_->named(typed.toStdString());
                else
                    flow_->cancel();
            });
    }

    void askReplace(const std::string& name) {
        ask({flow_->last()->changed ? "Preset changed. Replace it?" : "Replace preset?",
             "A preset named \"" + juce::String::fromUTF8(name.c_str()) + "\" already exists." +
                 juce::String::fromUTF8(words_.replacing),
             {},
             {{"Replace", 1}, {"Rename", 2}, {"Cancel", 0}},
             2,
             0},
            [this](int choice, const juce::String&) {
                if (choice == 1)
                    flow_->replace();
                else if (choice == 2)
                    flow_->rename();
                else
                    flow_->cancel();
            });
    }

    void showError(const std::string& message) {
        ask({juce::String::fromUTF8(words_.failed), juce::String::fromUTF8(message.c_str()), {}, {{"OK", 1}}, 1, 1},
            [this](int, const juce::String&) { flow_->dismissError(); });
    }

    void ask(StudioQuestion question, StudioDialogs::Answer answer) {
        dialogs_.ask(std::move(question), over_,
                     [this, answer = std::move(answer)](int choice, const juce::String& typed) {
                         answer(choice, typed);
                         settle();
                     });
    }

    void settle() {
        if (!flow_ || flow_->step() != PresetSaveFlow::Step::idle || !finished_)
            return;
        auto finished = std::move(finished_);
        finished_ = {};
        finished(); // may start the next conversation
    }

    std::function<void()> finished_;
    std::optional<PresetSaveFlow> flow_;
    StudioDialogs dialogs_;
    juce::Component* over_ = nullptr;
    Words words_;
};

} // namespace hba::host
