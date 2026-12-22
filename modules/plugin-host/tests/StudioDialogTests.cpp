// SPDX-License-Identifier: GPL-3.0-or-later
// The studio's dialog (hba/host/studio_dialog.h) and the save conversation held in it (hba/host/preset_save_dialog.h):
// its keys, its names to a screen reader, and its layout for a pointer and for fingers. That it takes each product's
// colours is EditorDialogTests.cpp's.
#include <hba/host/component_shot.h>
#include <hba/host/message_thread.h>
#include <hba/host/preset_save_dialog.h>
#include <hba/host/studio_dialog.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace {

using hba::host::StudioDialog;
using hba::host::StudioQuestion;

constexpr hba::ui::MenuLook kLime{0xff141417u, 0xfff3f1ecu, 0xffb3a900u, 0xff09090bu};

StudioQuestion replaceQuestion() {
    return {"Replace preset?",
            "A preset named \"Slow Glass\" already exists.",
            {},
            {{"Replace", 1}, {"Rename", 2}, {"Cancel", 0}},
            2,
            0};
}
StudioQuestion nameQuestion() { return {"Save preset", {}, "Slow Glass", {{"Save", 1}, {"Cancel", 0}}, 1, 0}; }

template <typename Part> std::vector<Part*> partsOf(const juce::Component& dialog) {
    std::vector<Part*> found;
    for (auto* child : dialog.getChildren()) {
        if (auto* part = dynamic_cast<Part*>(child))
            found.push_back(part);
        const auto inside = partsOf<Part>(*child);
        found.insert(found.end(), inside.begin(), inside.end());
    }
    return found;
}
juce::Button& button(const juce::Component& dialog, const juce::String& label) {
    for (auto* found : partsOf<juce::Button>(dialog))
        if (found->getButtonText() == label)
            return *found;
    FAIL("no button " << label);
    return *partsOf<juce::Button>(dialog).front();
}
juce::Rectangle<int> wordsOf(const juce::Component& dialog) {
    const auto* const words = partsOf<juce::Label>(dialog).front();
    return dialog.getLocalArea(words, words->getLocalBounds());
}
juce::TextEditor& field(const juce::Component& dialog) {
    const auto fields = partsOf<juce::TextEditor>(dialog);
    REQUIRE(fields.size() == 1);
    return *fields.front();
}

StudioDialog* shown() { return dynamic_cast<StudioDialog*>(juce::Component::getCurrentlyModalComponent()); }
bool showing(const juce::String& title) {
    return hba::host::runMessageThreadUntil([&] { return shown() != nullptr && shown()->getName() == title; });
}
// JUCE gives a closed box's answer in a message of its own, so one posted after it finds the answer given.
bool nothingShown() {
    if (!hba::host::runMessageThreadUntil([] { return juce::Component::getCurrentlyModalComponent() == nullptr; }))
        return false;
    const auto answered = std::make_shared<bool>(false);
    juce::MessageManager::callAsync([answered] { *answered = true; });
    return hba::host::runMessageThreadUntil([&] { return *answered; });
}
// As the system hands a key to the window: to the control focused, then to what holds it.
bool press(int key, juce::juce_wchar character = 0) {
    REQUIRE(shown() != nullptr);
    return shown()->getPeer()->handleKeyPress(juce::KeyPress(key, {}, character));
}
bool pressReturn() { return press(juce::KeyPress::returnKey, '\r'); }

// A preset folder of its own, with one preset in it.
struct Folder {
    Folder() {
        REQUIRE(dir.createDirectory().wasOk());
        REQUIRE(file("Slow Glass").replaceWithText("{\"name\":\"Slow Glass\"}"));
    }
    ~Folder() { dir.deleteRecursively(); }
    juce::File file(const juce::String& name) const { return dir.getChildFile(name + ".json"); }
    hba::host::PresetSaveFlow::Write writer() const {
        return [this](const std::string& name, bool replace) {
            return hba::host::writeUserPreset(hba::host::utf8Path(dir.getFullPathName().toStdString()), name, "new",
                                              replace);
        };
    }
    const juce::File dir = juce::File::createTempFile("presets");
};

} // namespace

TEST_CASE("Return at the replace question renames, and only its button replaces", "[dialog]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const Folder folder;
    hba::host::PresetSaveDialog dialog;
    int finished = 0;
    REQUIRE(dialog.open("Slow Glass", folder.writer(), nullptr, {}, [&] { ++finished; }));
    REQUIRE(showing("Save preset"));
    CHECK(pressReturn());
    REQUIRE(showing("Replace preset?"));
    CHECK(pressReturn());
    REQUIRE(showing("Save preset"));
    CHECK(folder.file("Slow Glass").loadFileAsString() == "{\"name\":\"Slow Glass\"}");
    CHECK(field(*shown()).getText() == "Slow Glass");

    CHECK(pressReturn());
    REQUIRE(showing("Replace preset?"));
    CHECK(finished == 0);
    button(*shown(), "Replace").triggerClick();
    REQUIRE(nothingShown());
    CHECK(folder.file("Slow Glass").loadFileAsString() == "new");
    CHECK(finished == 1);
}

TEST_CASE("A typed name is saved, Escape saves nothing, and an unusable name is asked for again", "[dialog]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const Folder folder;
    hba::host::PresetSaveDialog dialog;
    REQUIRE(dialog.open("Slow Glass", folder.writer()));
    REQUIRE(showing("Save preset"));
    CHECK_FALSE(dialog.open("Another", folder.writer())); // one conversation at a time
    field(*shown()).setText("Night Harbour");
    CHECK(press(juce::KeyPress::escapeKey));
    REQUIRE(nothingShown());
    CHECK_FALSE(folder.file("Night Harbour").existsAsFile());

    REQUIRE(dialog.open("???", folder.writer()));
    REQUIRE(showing("Save preset"));
    CHECK(pressReturn());
    REQUIRE(showing("Preset not saved"));
    CHECK(press(juce::KeyPress::escapeKey));
    REQUIRE(showing("Save preset"));
    field(*shown()).setText("Night Harbour");
    button(*shown(), "Save").triggerClick();
    REQUIRE(nothingShown());
    CHECK(folder.file("Night Harbour").loadFileAsString() == "new");
}

TEST_CASE("The name is what the keys go to first, whole, and Return's button where there is none", "[dialog]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    StudioDialog naming(nameQuestion(), kLime), replacing(replaceQuestion(), kLime);
    const auto first = [](StudioDialog& dialog) { return juce::KeyboardFocusTraverser().getDefaultComponent(&dialog); };
    CHECK_FALSE(naming.getWantsKeyboardFocus()); // a press on the box's ground leaves the focus where it is
    REQUIRE(first(naming) == &field(naming));
    field(naming).focusGained(juce::Component::focusChangedDirectly);
    CHECK(field(naming).getHighlightedText() == "Slow Glass");
    CHECK(first(replacing) == &button(replacing, "Rename"));
}

TEST_CASE("No key goes on from a dialog to the host", "[dialog]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    hba::host::StudioDialogs dialogs;
    std::optional<int> answered;
    for (const auto& question : {nameQuestion(), replaceQuestion()}) {
        INFO(question.title);
        answered.reset();
        dialogs.ask(question, nullptr, [&](int button, const juce::String&) { answered = button; });
        REQUIRE(showing(question.title));
        for (const int key : {int(juce::KeyPress::spaceKey), int(juce::KeyPress::F5Key), int(juce::KeyPress::upKey),
                              int(juce::KeyPress::deleteKey), int(juce::KeyPress::tabKey), int('a'), int('z')}) {
            INFO("key " << key);
            CHECK(press(key, key < 128 ? static_cast<juce::juce_wchar>(key) : 0));
        }
        CHECK(shown()->getPeer()->handleKeyPress(juce::KeyPress('s', juce::ModifierKeys::commandModifier, 's')));
        CHECK(shown()->keyStateChanged(true));
        CHECK(shown()->keyStateChanged(false));
        hba::host::runMessageThread(0.05);
        CHECK_FALSE(answered.has_value());
        CHECK(press(juce::KeyPress::escapeKey));
        REQUIRE(nothingShown());
        CHECK(answered == 0);
    }
}

TEST_CASE("A screen reader is told what a dialog asks and what each part is", "[dialog]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    StudioDialog dialog(replaceQuestion(), kLime);
    const juce::String spoken = "Replace preset?. A preset named \"Slow Glass\" already exists.";
    const auto handler = dialog.createAccessibilityHandler();
    CHECK(handler->getRole() == juce::AccessibilityRole::dialogWindow);
    CHECK(handler->getTitle() == "Replace preset?");
    CHECK(handler->getDescription() == spoken);
    const auto labels = partsOf<juce::Label>(dialog);
    REQUIRE(labels.size() == 1);
    CHECK(labels.front()->getText() == spoken);
    CHECK(partsOf<juce::Button>(dialog).size() == 3);
    StudioDialog naming(nameQuestion(), kLime);
    CHECK(field(naming).getName() == "name");
    CHECK(partsOf<juce::Label>(naming).front()->getText() == "Save preset");
}

TEST_CASE("The name takes the keys as its dialog opens, and Tab goes round the controls", "[dialog]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    hba::host::StudioDialogs dialogs;
    dialogs.ask(nameQuestion(), nullptr, {});
    REQUIRE(showing("Save preset"));
    auto& dialog = *shown();
    if (!hba::host::runMessageThreadUntil([&] { return dialog.hasKeyboardFocus(true); }))
        SKIP("this display gives no window the keyboard");
    CHECK(field(dialog).hasKeyboardFocus(true));
    CHECK(field(dialog).getHighlightedText() == "Slow Glass");
    for (juce::Component* next : std::initializer_list<juce::Component*>{
             &button(dialog, "Cancel"), &button(dialog, "Save"), &field(dialog), &button(dialog, "Cancel")}) {
        CHECK(press(juce::KeyPress::tabKey, '\t'));
        CHECK(juce::Component::getCurrentlyFocusedComponent() == next);
    }
}

TEST_CASE("Closing a dialog's window is its Escape", "[dialog]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    hba::host::StudioDialogs dialogs;
    std::optional<int> answered;
    dialogs.ask({"Move?", {}, {}, {{"Move", 1}, {"Keep", 7}}, 1, 7}, nullptr,
                [&](int button, const juce::String&) { answered = button; });
    REQUIRE(showing("Move?"));
    shown()->getPeer()->handleUserClosingWindow();
    REQUIRE(nothingShown());
    CHECK(answered == 7);
}

TEST_CASE("An answer may end the dialogs' owner", "[dialog]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto dialogs = std::make_unique<hba::host::StudioDialogs>();
    dialogs->tell("First", "It happened.", nullptr, [&] { dialogs.reset(); });
    dialogs->tell("Second", "It happened.", nullptr);
    REQUIRE(showing("First"));
    CHECK(pressReturn());
    CHECK(nothingShown());
    CHECK(dialogs == nullptr);
}

TEST_CASE("A dialog let go of past the edge of the screen comes back whole", "[dialog]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    hba::host::StudioDialogs dialogs;
    dialogs.ask(replaceQuestion(), nullptr, {});
    REQUIRE(showing("Replace preset?"));
    auto& dialog = *shown();
    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent release(juce::Desktop::getInstance().getMainMouseSource(), {4.0f, 4.0f},
                                   juce::ModifierKeys::noModifiers, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &dialog, &dialog, now,
                                   {4.0f, 4.0f}, now, 1, true);
    const auto screen = dialog.getParentMonitorArea();
    const auto away = [&](int x, int y) {
        dialog.setTopLeftPosition(x, y);
        const auto left = dialog.getPosition();
        dialog.mouseUp(release);
        INFO("from " << left.toString() << " to " << dialog.getBounds().toString() << " on " << screen.toString());
        CHECK_FALSE(screen.contains(juce::Rectangle<int>(dialog.getBounds()).withPosition(left)));
        CHECK(screen.contains(dialog.getBounds()));
    };
    away(screen.getX() - 100, screen.getCentreY());
    away(screen.getRight() - 100, screen.getCentreY());
    away(screen.getCentreX(), screen.getBottom() - 40);
}

// An editor with dialogs in its own view, as on iOS.
struct EditorView {
    EditorView() {
        editor.setBounds(40, 40, 834, 600);
        editor.addToDesktop(0);
        editor.setVisible(true);
    }
    void* told() { return juce::AccessibilityHandler::getNativeChildForComponent(editor); }
    static void* viewOf(const StudioDialog& dialog) { return dialog.getPeer()->getNativeHandle(); }

    juce::Component editor;
};

TEST_CASE("In an editor's own view, a dialog covers it and a screen reader is told of it", "[dialog]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    EditorView view;
    {
        StudioDialog dialog(nameQuestion(), kLime, hba::host::kTouchDialog);
        dialog.ask(&view.editor, nullptr);
        CHECK(dialog.getLocalBounds() == view.editor.getLocalBounds());
        CHECK(view.told() == EditorView::viewOf(dialog));
    }
    CHECK(view.told() == nullptr);
}

// JUCE cannot stack two views of one X11 window: it restacks the window that holds them, against itself.
#if !JUCE_LINUX
TEST_CASE("Of the dialogs open in an editor's own view, a screen reader is told of the one on top", "[dialog]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    EditorView view;
    {
        StudioDialog rename(nameQuestion(), kLime, hba::host::kTouchDialog);
        rename.ask(&view.editor, nullptr);
        {
            StudioDialog error(replaceQuestion(), kLime, hba::host::kTouchDialog);
            error.ask(&view.editor, nullptr);
            CHECK(view.told() == EditorView::viewOf(error));
            error.exitModalState(0);
            error.close();
            CHECK(view.told() == EditorView::viewOf(rename)); // though the error is not deleted yet
        }
        CHECK(view.told() == EditorView::viewOf(rename));
        auto under = std::make_unique<StudioDialog>(replaceQuestion(), kLime, hba::host::kTouchDialog);
        under->ask(&view.editor, nullptr);
        rename.toFront(true);
        under.reset();
        CHECK(view.told() == EditorView::viewOf(rename));
    }
    CHECK(view.told() == nullptr);
}
#endif

TEST_CASE("Return's button stands at the right, Escape's beside it and any other apart", "[dialog]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    StudioDialog dialog(replaceQuestion(), kLime);
    const auto replace = button(dialog, "Replace").getBounds(), rename = button(dialog, "Rename").getBounds(),
               cancel = button(dialog, "Cancel").getBounds();
    const int padding = hba::host::kPointerDialog.padding, gap = hba::host::kPointerDialog.gap;
    CHECK(replace.getX() == padding);
    CHECK(rename.getRight() == dialog.getWidth() - padding);
    CHECK(cancel.getRight() + gap == rename.getX());
    CHECK(replace.getRight() + gap <= cancel.getX());
}

TEST_CASE("Fingers get 44 points, clear of the keyboard, in every shape of window", "[dialog]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const int target = static_cast<int>(hba::ui::TouchRouter::kTarget);
    struct Shape {
        int width, height, keyboard;
    };
    // An 11-inch iPad on its side and upright, half of it, and Slide Over.
    for (const auto [width, height, keyboard] :
         {Shape{1194, 834, 430}, Shape{834, 1194, 350}, Shape{590, 834, 430}, Shape{320, 834, 430}})
        for (const auto& question : {nameQuestion(), replaceQuestion()}) {
            INFO(question.title << " in " << width << " x " << height);
            juce::Component host;
            host.setSize(1000, 1000);
            StudioDialog dialog(question, kLime, hba::host::kTouchDialog);
            dialog.standOver(host);
            host.setSize(width, height); // as the screen turns
            REQUIRE(dialog.getLocalBounds() == host.getLocalBounds());

            const auto before = dialog.card();
            const auto covered = dialog.getLocalBounds().removeFromBottom(keyboard);
            for (const bool typing : {false, true}) {
                INFO((typing ? "with the keyboard open" : "with no keyboard"));
                dialog.setKeyboard(typing ? covered : juce::Rectangle<int>());
                CHECK(dialog.getLocalBounds().contains(dialog.card()));
                if (typing)
                    CHECK(dialog.card().getBottom() <= covered.getY());
                std::vector<juce::Rectangle<int>> targets;
                for (auto* each : partsOf<juce::Button>(dialog))
                    targets.push_back(each->getBounds());
                for (auto* each : partsOf<juce::TextEditor>(dialog))
                    targets.push_back(each->getBounds());
                for (std::size_t i = 0; i < targets.size(); ++i) {
                    CHECK(targets[i].getWidth() >= target);
                    CHECK(targets[i].getHeight() >= target);
                    CHECK(dialog.card().contains(targets[i]));
                    for (std::size_t j = i + 1; j < targets.size(); ++j)
                        CHECK_FALSE(targets[i].intersects(targets[j]));
                }
            }
            if (question.name) // it is asked for where the keyboard will leave it, so nothing jumps as it opens
                CHECK(dialog.card() == before);
        }
}

TEST_CASE("A long path wraps inside the box, and every line of it shows", "[dialog]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    juce::String path = "/Users/you/Music/Human Being Audio/";
    for (int i = 0; i < 12; ++i)
        path << "AFolderWithNoSpacesInItsName";
    for (const auto& measures : {hba::host::kPointerDialog, hba::host::kTouchDialog}) {
        StudioDialog dialog({"Preset not saved", path + "\nNo space left", {}, {{"OK", 1}}, 1, 1}, kLime, measures);
        if (measures.fingers)
            dialog.setSize(834, 1194);
        const auto words = wordsOf(dialog);
        CHECK(words.getBottom() <= button(dialog, "OK").getY());
        // Nothing but the box's own ground between the words and its right-hand edge.
        const auto shot = dialog.createComponentSnapshot(dialog.getLocalBounds(), false, 1.0f);
        const auto margin = juce::Rectangle<int>::leftTopRightBottom(words.getRight() + 1, words.getY(),
                                                                     dialog.card().getRight() - 2, words.getBottom());
        CHECK(hba::host::pixelsOf(shot.getClippedImage(margin), kLime.ground) ==
              margin.getWidth() * margin.getHeight());
        // The last line, whose words end the text, is drawn.
        const auto last = juce::Rectangle<int>(words).removeFromBottom(juce::roundToInt(measures.text));
        CHECK(hba::host::pixelsOf(shot.getClippedImage(last), kLime.ground) < last.getWidth() * last.getHeight());
    }
}

TEST_CASE("Words too long for the window scroll, and the buttons stay in it", "[dialog]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    juce::String refused = "These files couldn't be imported:";
    for (int i = 0; i < 12; ++i)
        refused << "\nA preset with quite a long name " << i << ".json isn't one of Nitride's.";
    for (const auto& measures : {hba::host::kPointerDialog, hba::host::kTouchDialog}) {
        INFO((measures.fingers ? "fingers" : "pointer"));
        StudioDialog dialog({"Presets not imported", refused, {}, {{"OK", 1}}, 1, 1}, kLime, measures);
        // A host's short view, and a desktop screen the box is taller than.
        dialog.setSize(measures.fingers ? 834 : dialog.getWidth(), 280);
        const auto ok = button(dialog, "OK").getBounds();
        CHECK(dialog.getLocalBounds().contains(dialog.card()));
        CHECK(dialog.card().contains(ok));

        const auto* const page = partsOf<juce::Viewport>(dialog).front();
        CHECK(page->getBottom() <= ok.getY());
        CHECK(wordsOf(dialog).getY() == page->getY());
        CHECK(wordsOf(dialog).getBottom() > page->getBottom());
        hba::host::keepShot(dialog.createComponentSnapshot(dialog.getLocalBounds(), false, 2.0f),
                            measures.fingers ? "dialog-long-touch" : "dialog-long-pointer");
        for (int i = 0; i < 100; ++i)
            CHECK(dialog.keyPressed(juce::KeyPress(juce::KeyPress::pageDownKey)));
        CHECK(hba::host::runMessageThreadUntil([&] { return wordsOf(dialog).getBottom() == page->getBottom(); }));
        const auto last = page->getBounds().removeFromBottom(juce::roundToInt(measures.text));
        CHECK(hba::host::pixelsOf(dialog.createComponentSnapshot(last, false, 1.0f), kLime.ground) <
              last.getWidth() * last.getHeight());
    }
}

TEST_CASE("Questions wait their turn, and one is not asked twice", "[dialog]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    std::vector<std::string> told;
    {
        hba::host::StudioDialogs dialogs;
        for (const char* title : {"First", "First", "Second", "Second"})
            dialogs.tell(title, "It happened.", nullptr, [&told, title] { told.emplace_back(title); });
        REQUIRE(showing("First"));
        CHECK(pressReturn());
        REQUIRE(showing("Second"));
        CHECK(told == std::vector<std::string>{"First"});
        CHECK(pressReturn());
        REQUIRE(nothingShown());
        CHECK(told == std::vector<std::string>{"First", "Second"});
        dialogs.tell("Third", "It happened.", nullptr, [&told] { told.emplace_back("Third"); });
        REQUIRE(showing("Third"));
    }
    // Its owner's end closes it, unanswered.
    CHECK(nothingShown());
    CHECK(told.size() == 2);
}
