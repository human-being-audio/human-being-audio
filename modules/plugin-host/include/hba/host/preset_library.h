// SPDX-License-Identifier: GPL-3.0-or-later
// The preset library's file actions on screen, the same in every product (hba/host/preset_files.h does the work):
// rename the player's own presets or move them to the trash, export one, import files, show the folder. The
// plug-in's editor owns it and hands it to the kit's library through Model::presetFiles.
//
// Finding a preset among the player's files, reading imports, copying an export and the trash run on a worker
// thread, as the folder may be on a slow disk; each answer comes back to the message thread. A rename or an import
// is written through the save conversation on the message thread, as a save is.
#pragma once

#include <hba/host/directory.h>
#include <hba/host/host_programs.h>
#include <hba/host/preset_bank.h>
#include <hba/host/preset_files.h>
#include <hba/host/preset_save_dialog.h>
#include <hba/host/system_trash.h>
#include <hba/kit/model.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <studio/Product.h>

#include <algorithm>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace hba::host {

class PresetLibrary {
  public:
    PresetLibrary(HostPrograms& programs, hba::kit::Model& model, juce::Component& over)
        : programs_(programs), model_(model), over_(over) {
        auto& files = model_.presetFiles;
        files.firstUser = programs_.factoryCount();
        files.rename = [this](int index) { rename(index); };
        files.trash = [this](int index) { trash(index); };
        files.exportFile = [this](int index) { exportPreset(index); };
        files.import = [this] { import(); };
        files.showFolder = [this] { showFolder(); };
        files.favouritesFailed = [this] {
            tell("Favourites not saved", "Check that Favourites.json is readable and writable, then try again.");
        };
    }

    ~PresetLibrary() {
        model_.presetFiles = {};
        *alive_ = false;
        if (window_ != nullptr)
            window_->exitModalState(0);
        pool_.removeAllJobs(true, 4000);
    }

    PresetLibrary(const PresetLibrary&) = delete;
    PresetLibrary& operator=(const PresetLibrary&) = delete;

    // Imports `files` into the player's folder, as the import dialog's choice does.
    void importFiles(std::vector<std::filesystem::path> files) {
        inBackground(
            [files = std::move(files), reads = programs_.bank().reads] {
                std::vector<PresetImport> read;
                for (const auto& file : files)
                    read.push_back(readPresetImport(file, hba::product::presetVersion, reads));
                return read;
            },
            [this](std::vector<PresetImport> read) {
                for (auto& item : read)
                    imports_.push_back(std::move(item));
                importNext();
            });
    }

  private:
    struct Target {
        std::string name, category;
    };

    // One of the player's presets, as the library lists it: factory presets come first and are not files.
    std::optional<Target> target(int index) const {
        const auto list = model_.presets();
        if (index < programs_.factoryCount() || index >= static_cast<int>(list.size()))
            return std::nullopt;
        const auto& info = list[static_cast<std::size_t>(index)];
        return Target{info.name, info.category};
    }

    // Where the product reads the player's presets, in its order. Livecut Redux also reads the folder its earlier
    // releases kept; no other product writes there.
    std::vector<std::filesystem::path> folders() const {
        return {utf8Path(programs_.bank().userFolder.getFullPathName().toStdString()),
                utf8Path(earlierUserPresetDirectory(hba::product::name).getFullPathName().toStdString())};
    }

    static juce::File fileOf(const std::filesystem::path& path) {
        return juce::File(juce::String::fromUTF8(pathText(path).c_str()));
    }

    static juce::String text(const std::string& s) { return juce::String::fromUTF8(s.c_str()); }

    template <typename Work, typename Done> void inBackground(Work work, Done done) {
        pool_.addJob([alive = std::weak_ptr<bool>(alive_), work = std::move(work), done = std::move(done)]() mutable {
            auto result = work();
            juce::MessageManager::callAsync([alive, done = std::move(done), result = std::move(result)]() mutable {
                if (const auto live = alive.lock(); live && *live)
                    done(std::move(result));
            });
        });
    }

    template <typename Then> void find(const Target& preset, Then then) {
        inBackground([where = folders(), preset] { return findUserPresetFile(where, preset.category, preset.name); },
                     std::move(then));
    }

    // The list changed on disk: the product reads it again, and so does the library.
    void changed() {
        auto& bank = programs_.bank();
        bank.rescan();
        // A product that keeps the shown preset's place in the list finds it again, so the arrows step from it.
        bank.setCurrentName(bank.currentName());
    }

    void report(const PresetFileResult& result, const char* failedTo, const char* title) {
        if (result.status == PresetFileStatus::missing)
            changed();
        tell(title, describePresetFile(result, hba::product::name, failedTo));
    }

    static constexpr const char* trashName() {
#if JUCE_WINDOWS
        return "Recycle Bin";
#else
        return "Trash";
#endif
    }

    void rename(int index) {
        const auto chosen = target(index);
        if (!chosen)
            return;
        find(*chosen, [this, preset = *chosen](PresetFileResult found) {
            if (!found)
                return report(found, "be renamed", "Preset not renamed");
            dialog_.open(preset.name,
                         [this, preset, file = found.file](const std::string& name, bool replace) {
                             auto result = renameUserPreset(file, name, replace, moveToSystemTrash);
                             if (result.ok())
                                 renamed(preset, result.name);
                             else if (result.status == PresetSaveStatus::missing)
                                 changed();
                             return result;
                         },
                         &over_, {"Rename preset", "Rename", "Preset not renamed", replacingWords()});
        });
    }

    // Its star and, when it is the preset the session shows, the session's name go with it.
    void renamed(const Target& preset, const std::string& name) {
        if (!model_.editFavourites([&](auto& keys) {
                if (auto updated = renamedFavourites(keys, preset.category, preset.name, name))
                    keys = std::move(*updated);
            }))
            model_.presetFiles.favouritesFailed();
        auto& bank = programs_.bank();
        const auto selected = target(model_.selectedPresetIndex());
        if (selected && selected->category == preset.category && selected->name == preset.name &&
            bank.currentName() == preset.name)
            bank.userPresetWritten(name, preset.category);
        else
            changed();
    }

    static const char* replacingWords() {
#if JUCE_WINDOWS
        return " Replacing it moves it to the Recycle Bin.";
#else
        return " Replacing it moves it to the Trash.";
#endif
    }

    void trash(int index) {
        const auto chosen = target(index);
        if (!chosen)
            return;
        const auto title = juce::String("Move to ") + trashName() + "?";
        const auto message = "\"" + text(chosen->category) + "/" + text(chosen->name) + "\" goes to the " +
                             trashName() + ", where it can be put back from.";
        ask(title, message, {juce::String("Move to ") + trashName(), "Cancel"}, [this, preset = *chosen](int choice) {
            if (choice != 1)
                return;
            inBackground(
                [where = folders(), preset] {
                    auto found = findUserPresetFile(where, preset.category, preset.name);
                    return found ? trashUserPreset(found.file, moveToSystemTrash) : found;
                },
                [this](PresetFileResult result) {
                    if (!result)
                        return report(result, (std::string("be moved to the ") + trashName()).c_str(),
                                      "Preset not moved");
                    changed();
                });
        });
    }

    void exportPreset(int index) {
        const auto chosen = target(index);
        if (!chosen)
            return;
        find(*chosen, [this](PresetFileResult found) {
            if (!found)
                return report(found, "be exported", "Preset not exported");
            const auto start =
                (exportFolder_.isDirectory() ? exportFolder_
                                             : juce::File::getSpecialLocation(juce::File::userDocumentsDirectory))
                    .getChildFile(fileOf(found.file).getFileName());
            chooser_ = std::make_unique<juce::FileChooser>("Export preset", start, "*.json");
            chooser_->launchAsync(
                juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                    juce::FileBrowserComponent::warnAboutOverwriting,
                [this, alive = std::weak_ptr<bool>(alive_), source = found.file](const juce::FileChooser& chooser) {
                    const auto live = alive.lock();
                    auto destination = chooser.getResult();
                    if (!live || !*live || destination == juce::File{})
                        return;
                    // The system's dialog asked about replacing the name chosen; one given ".json" after is not
                    // replaced unasked.
                    const bool asked = destination.hasFileExtension("json");
                    if (!asked)
                        destination = juce::File(destination.getFullPathName() + ".json");
                    exportFolder_ = destination.getParentDirectory();
                    inBackground([source, to = utf8Path(destination.getFullPathName().toStdString()),
                                  asked] { return exportPresetFile(source, to, asked); },
                                 [this](PresetFileResult result) {
                                     if (!result)
                                         report(result, "be exported", "Preset not exported");
                                 });
                });
        });
    }

    void import() {
        const auto start = importFolder_.isDirectory()
                               ? importFolder_
                               : juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
        chooser_ = std::make_unique<juce::FileChooser>("Import presets", start, "*.json");
        chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles |
                                  juce::FileBrowserComponent::canSelectMultipleItems,
                              [this, alive = std::weak_ptr<bool>(alive_)](const juce::FileChooser& chooser) {
                                  const auto live = alive.lock();
                                  if (!live || !*live || chooser.getResults().isEmpty())
                                      return;
                                  std::vector<std::filesystem::path> files;
                                  for (const auto& file : chooser.getResults())
                                      files.push_back(utf8Path(file.getFullPathName().toStdString()));
                                  importFolder_ = chooser.getResults().getFirst().getParentDirectory();
                                  importFiles(std::move(files));
                              });
    }

    // One file at a time: each may ask about a clash, or report why it was not taken. The next is posted, never
    // called: a file that asks nothing finishes inside openWith, and thousands in a row would nest that deep.
    void importNext() {
        if (busy_)
            return;
        if (imports_.empty())
            return changed();
        auto item = std::move(imports_.front());
        imports_.pop_front();
        busy_ = true;
        const auto next = [this] {
            juce::MessageManager::callAsync([this, alive = std::weak_ptr<bool>(alive_)] {
                if (const auto live = alive.lock(); !live || !*live)
                    return;
                busy_ = false;
                importNext();
            });
        };
        if (!item.result) {
            // Every file refused when it was read is told at once, and the rest go on.
            std::vector<PresetFileResult> refused{item.result};
            const auto taken = std::stable_partition(imports_.begin(), imports_.end(),
                                                     [](const PresetImport& other) { return other.result.ok(); });
            for (auto it = taken; it != imports_.end(); ++it)
                refused.push_back(it->result);
            imports_.erase(taken, imports_.end());
            tell(refused.size() == 1 ? "Preset not imported" : "Presets not imported",
                 describeRefusedImports(refused, hba::product::name), next);
            return;
        }
        const auto folder = folders().front();
        const bool asked = dialog_.openWith(
            item.result.name,
            [folder, body = item.text, reads = programs_.bank().reads](const std::string& name,
                                                                       bool replace) { // a copy: it may wait a turn
                return importUserPreset(folder, body, name, replace, moveToSystemTrash, reads);
            },
            &over_, {"Import preset", "Import", "Preset not imported", replacingWords()}, next);
        if (!asked) { // a rename's conversation is open: this one waits for it
            busy_ = false;
            imports_.push_front(std::move(item));
            juce::Timer::callAfterDelay(400, [alive = std::weak_ptr<bool>(alive_), this] {
                if (const auto live = alive.lock(); live && *live)
                    importNext();
            });
        }
    }

    void showFolder() {
        const auto folder = programs_.bank().userFolder;
        if (ensureDirectory(folder).failed()) {
            tell("Folder not found", "The preset folder couldn't be made:\n" + folder.getFullPathName().toStdString());
            return;
        }
        if (!folder.startAsProcess())
            folder.revealToUser();
    }

    void tell(const juce::String& title, const std::string& message, std::function<void()> then = {}) {
        ask(title, text(message), {"OK"}, [then = std::move(then)](int) {
            if (then)
                then();
        });
    }

    // A question in a window this owns, so closing the editor closes it. Buttons answer 1, 2, ... in order; Escape
    // and closing answer 0. One window at a time: a question asked while another is open waits for it, so every
    // answer is given (an import goes on after its error is read); one already open or waiting is not asked twice
    // (a held Delete key repeats).
    void ask(const juce::String& title, const juce::String& message, std::vector<juce::String> buttons,
             std::function<void(int)> answer) {
        const auto same = [&](const Question& q) { return q.title == title && q.message == message; };
        if ((window_ != nullptr && same(showing_)) || std::any_of(questions_.begin(), questions_.end(), same))
            return;
        questions_.push_back({title, message, std::move(buttons), std::move(answer)});
        if (window_ == nullptr)
            askNext();
    }

    void askNext() {
        if (questions_.empty())
            return;
        showing_ = std::move(questions_.front());
        questions_.pop_front();
        const auto& buttons = showing_.buttons;
        window_ = std::make_unique<juce::AlertWindow>(showing_.title, showing_.message,
                                                      buttons.size() > 1 ? juce::MessageBoxIconType::QuestionIcon
                                                                         : juce::MessageBoxIconType::WarningIcon,
                                                      &over_);
        for (std::size_t i = 0; i < buttons.size(); ++i) {
            const bool last = i + 1 == buttons.size();
            window_->addButton(buttons[i], last && buttons.size() > 1 ? 0 : static_cast<int>(i) + 1,
                               last ? juce::KeyPress(juce::KeyPress::escapeKey) : juce::KeyPress{},
                               last ? juce::KeyPress(juce::KeyPress::returnKey) : juce::KeyPress{});
        }
        window_->enterModalState(
            true, juce::ModalCallbackFunction::create([this, guard = std::weak_ptr<bool>(alive_)](int choice) {
                const auto alive = guard.lock();
                if (!alive || !*alive || window_ == nullptr)
                    return;
                window_->setVisible(false);    // a dismissed AlertWindow stays on screen
                retired_ = std::move(window_); // kept while its own callback runs
                const auto answer = std::move(showing_.answer);
                if (answer)
                    answer(choice);
                if (window_ == nullptr)
                    askNext();
            }));
    }

    HostPrograms& programs_;
    hba::kit::Model& model_;
    juce::Component& over_;
    PresetSaveDialog dialog_;
    std::unique_ptr<juce::FileChooser> chooser_;
    struct Question {
        juce::String title, message;
        std::vector<juce::String> buttons;
        std::function<void(int)> answer;
    };
    std::unique_ptr<juce::AlertWindow> window_, retired_;
    Question showing_;
    std::deque<Question> questions_;
    std::deque<PresetImport> imports_;
    bool busy_ = false;
    juce::File importFolder_, exportFolder_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
    juce::ThreadPool pool_{juce::ThreadPoolOptions{}.withThreadName("Presets").withNumberOfThreads(1)};
};

} // namespace hba::host
