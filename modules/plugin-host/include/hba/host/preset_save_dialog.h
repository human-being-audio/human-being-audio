// SPDX-License-Identifier: GPL-3.0-or-later
// The save conversation of hba/host/preset_save.h on screen, the same in every product.
// The name is typed into a JUCE dialog because text entry inside a plug-in's own view is unreliable in some hosts.
#pragma once

#include <hba/host/preset_save.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace hba::host {

// Owned by the product's editor model: closing the editor closes the dialog and drops any answer still to come.
class PresetSaveDialog {
  public:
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
    void open(const std::string& suggested, PresetSaveFlow::Write write, juce::Component* over = nullptr) {
        if (flow_ && flow_->step() != PresetSaveFlow::Step::idle) {
            if (window_ != nullptr)
                window_->toFront(true);
            return;
        }
        over_ = over;
        flow_.emplace(PresetSaveFlow::Prompts{[this](const std::string& name) { askName(name); },
                                              [this](const std::string& name) { askReplace(name); },
                                              [this](const std::string& message) { showError(message); }},
                      std::move(write));
        flow_->start(suggested);
    }

    [[nodiscard]] bool isOpen() const noexcept { return flow_ && flow_->step() != PresetSaveFlow::Step::idle; }

  private:
    void askName(const std::string& name) {
        auto window = makeWindow("Save preset", {}, juce::MessageBoxIconType::NoIcon);
        window->addTextEditor("name", juce::String::fromUTF8(name.c_str()));
        window->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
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
                                 "A preset named \"" + juce::String::fromUTF8(name.c_str()) + "\" already exists.",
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
        auto window = makeWindow("Preset not saved", juce::String::fromUTF8(message.c_str()),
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
                                 }));
    }

    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
    std::optional<PresetSaveFlow> flow_;
    std::unique_ptr<juce::AlertWindow> window_;
    std::unique_ptr<juce::AlertWindow> retired_;
    juce::Component* over_ = nullptr;
};

} // namespace hba::host
