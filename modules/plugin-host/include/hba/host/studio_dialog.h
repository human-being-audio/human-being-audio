// SPDX-License-Identifier: GPL-3.0-or-later
// The questions and errors an editor asks in a box of its own, drawn in that editor's look as its menus are. JUCE's
// rather than the kit's: its text field takes every language's keyboard on every system, a screen reader reads it, and
// a window of its own keeps what is typed from the host's shortcuts and can reach past a small editor.
//
// On a desktop the box is a window. On iOS it stands in the editor's own view, over a shade: an Audio Unit extension
// has no window scene for JUCE to open a window in.
#pragma once

#include <hba/host/juce_menu.h>
#include <hba/host/kit_model_host.h>
#include <hba/host/studio_text.h>
#include <hba/ui/menu_look.h>
#include <hba/ui/touch_router.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace hba::host {

struct StudioQuestion {
    struct Button {
        juce::String label;
        int answer = 0;
    };

    juce::String title, message;
    std::optional<juce::String> name; // asks for one, starting from this
    std::vector<Button> buttons;
    int onReturn = 0, onEscape = 0; // the answers those keys give; Return's button is drawn as the main one
};

// In logical pixels, whatever size the editor is shown at.
struct DialogMeasures {
    float title, text; // type sizes
    int width, padding, gap, field, button, leastButton;
    bool fingers; // over a shade in the area it is given, clear of the on-screen keyboard; else a window of its own
};
inline constexpr DialogMeasures kPointerDialog{15.0f, 13.0f, 380, 20, 8, 32, 30, 80, false};
inline constexpr DialogMeasures kTouchDialog{18.0f, 16.0f, 440, 24, 10, 46, 46, 104, true};
#if JUCE_IOS
inline constexpr DialogMeasures kDialog = kTouchDialog;
#else
inline constexpr DialogMeasures kDialog = kPointerDialog;
#endif
static_assert(kTouchDialog.field >= hba::ui::TouchRouter::kTarget &&
                  kTouchDialog.button >= hba::ui::TouchRouter::kTarget,
              "A finger needs 44 points: keep the touch dialog's field and buttons at least that tall.");

class DialogLook final : public JuceMenuLook {
  public:
    explicit DialogLook(const hba::ui::MenuLook& look) : JuceMenuLook(look), look_(look) {
        const auto ink = juce::Colour(look.ink), accent = juce::Colour(look.accent);
        setColour(juce::TextEditor::textColourId, ink);
        setColour(juce::TextEditor::highlightColourId, accent.withAlpha(0.35f));
        setColour(juce::TextEditor::highlightedTextColourId, ink);
        setColour(juce::CaretComponent::caretColourId, accent);
        setColour(juce::ScrollBar::thumbColourId, ink.withAlpha(0.3f));
    }

    void fillTextEditorBackground(juce::Graphics& g, int width, int height, juce::TextEditor&) override {
        g.setColour(juce::Colour(look_.field()));
        g.fillRoundedRectangle(juce::Rectangle<int>(width, height).toFloat(), kFieldCorner);
    }
    void drawTextEditorOutline(juce::Graphics& g, int width, int height, juce::TextEditor& field) override {
        const auto area = juce::Rectangle<int>(width, height).toFloat().reduced(0.5f);
        g.setColour(field.hasKeyboardFocus(true) ? juce::Colour(look_.accent).withAlpha(0.75f)
                                                 : juce::Colour(look_.border()));
        g.drawRoundedRectangle(area, kFieldCorner - 0.5f, 1.0f);
    }

  private:
    static constexpr float kFieldCorner = 4.0f; // the kit's own field (hba/kit/field.h)
    const hba::ui::MenuLook look_;
};

class StudioDialog final : public juce::TopLevelWindow, private juce::ComponentListener {
  public:
    StudioDialog(StudioQuestion question, const hba::ui::MenuLook& look, const DialogMeasures& measures = kDialog)
        : TopLevelWindow(question.title, false), question_(std::move(question)), look_(look), measures_(measures),
          drawnIn_(look), words_(*this) {
        // Read to a screen reader with the box, and again as the text in it.
        const auto spoken = question_.message.isEmpty() ? question_.title : question_.title + ". " + question_.message;
        setDescription(spoken);
        words_.setText(spoken, juce::dontSendNotification);
        page_.setViewedComponent(&words_, false);
        page_.setScrollBarsShown(true, false);
        page_.setScrollBarThickness(kScrollBar);
        page_.setWantsKeyboardFocus(false);
        setLookAndFeel(&drawnIn_);
        setDropShadowEnabled(!measures_.fingers);
        setOpaque(!measures_.fingers && !juce::Desktop::canUseSemiTransparentWindows());
        onScreen_.setMinimumOnscreenAmounts(kWhole, kWhole, kWhole, kWhole);
        addAndMakeVisible(page_);
        if (question_.name) {
            field_ = std::make_unique<juce::TextEditor>("name");
            field_->setFont(studioFont(hba::ui::fonts::Inter_Regular_ttf, measures_.text));
            field_->setJustification(juce::Justification::centredLeft);
            field_->setIndents(measures_.gap, 0);
            field_->setSelectAllWhenFocused(true);
            field_->setEscapeAndReturnKeysConsumed(false);
            field_->setText(*question_.name, false);
            addAndMakeVisible(*field_);
        }
        for (const auto& asked : question_.buttons) {
            auto button = std::make_unique<DialogButton>(asked.label, look_, buttonFont_, isMain(asked));
            button->onClick = [this, answer = asked.answer] { exitModalState(answer); };
            addAndMakeVisible(*button);
            buttons_.push_back(std::move(button));
        }
        // The keys go to a control inside, never to the box: a press on its ground would take them from the name.
        setWantsKeyboardFocus(false);
        firstControl().setExplicitFocusOrder(1);
        setSize(measures_.width, layOut(measures_.width, kWhole));
    }

    ~StudioDialog() override {
        leaveHost();
        giveAwayKeyboardFocus();
        setLookAndFeel(nullptr);
    }

    // Opens it over the editor `over`, or in the middle of the screen without one. `callback` is given the answer.
    void ask(juce::Component* over, juce::ModalComponentManager::Callback* callback) {
        if (over != nullptr)
            desktopScale_ = juce::Component::getApproximateScaleFactorForComponent(over);
        setAssociatedComponent(over);
        setAlwaysOnTop(juce::WindowUtils::areThereAnyAlwaysOnTopWindows());
        auto* const peer = measures_.fingers && over != nullptr ? over->getPeer() : nullptr;
        if (peer != nullptr) {
            Component::addToDesktop(getDesktopWindowStyleFlags(), peer->getNativeHandle());
            standOver(peer->getComponent());
            parentSizeChanged(); // the keyboard may be open from the question before
        } else {
            TopLevelWindow::addToDesktop();
            centreAroundComponent(over, getWidth(), getHeight());
        }
        enterModalState(true, callback);
        if (host_ != nullptr)
            tellScreenReaders(*host_);
    }

    // Takes it off the screen, answered.
    void close() {
        setVisible(false);
        leaveHost();
    }

    // Stands over `host`, all of it, wherever it goes.
    void standOver(juce::Component& host) {
        host_ = &host;
        host.addComponentListener(this);
        setBounds(host.getLocalBounds());
    }

    // The area the on-screen keyboard covers, on the screen.
    void setKeyboard(juce::Rectangle<int> covered) {
        keyboard_ = covered;
        resized();
        repaint();
    }

    juce::String name() const { return field_ != nullptr ? field_->getText() : juce::String(); }
    juce::Rectangle<int> card() const { return card_; }

    void paint(juce::Graphics& g) override {
        if (measures_.fingers)
            g.fillAll(juce::Colours::black.withAlpha(0.55f));
        const auto card = card_.toFloat();
        const float corner = isOpaque() ? 0.0f : kPanelCorner;
        g.setColour(juce::Colour(look_.ground));
        g.fillRoundedRectangle(card, corner);
        g.setColour(juce::Colour(look_.border()));
        g.drawRoundedRectangle(card.reduced(0.5f), std::max(0.0f, corner - 0.5f), 1.0f);
    }

    void resized() override {
        if (!measures_.fingers) {
            card_ = getLocalBounds();
            layOut(card_.getWidth(), card_.getHeight());
            return;
        }
        auto room = getLocalBounds();
        if (!keyboard_.isEmpty())
            room.setBottom(std::clamp(getLocalArea(nullptr, keyboard_).getY(), room.getY(), room.getBottom()));
        const int most = room.getHeight() - 2 * measures_.gap;
        // A name is asked for in the upper two fifths, which the keyboard leaves free even on an iPad on its side, so
        // the box need not move as it opens.
        if (field_ != nullptr)
            room.setHeight(std::min(room.getHeight(), getHeight() * 2 / 5));
        const int width = std::min(measures_.width, getWidth() - 2 * measures_.padding);
        const int height = layOut(width, most);
        card_ = juce::Rectangle<int>(width, height).withCentre(room.getCentre());
        card_.setY(std::max(measures_.gap, std::min(card_.getY(), room.getBottom() - height)));
        layOut(width, most);
    }

    void mouseDown(const juce::MouseEvent& e) override {
        if (!measures_.fingers)
            dragger_.startDraggingComponent(this, e);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!measures_.fingers)
            dragger_.dragComponent(this, e, nullptr);
    }
    // Let go of, it comes back whole onto the screen. JUCE lets no limit hold a window it is dragging on Windows and
    // Linux: the pointer's own place overrides it.
    void mouseUp(const juce::MouseEvent&) override {
        if (!measures_.fingers)
            onScreen_.checkComponentBounds(this);
    }

    void userTriedToCloseWindow() override { exitModalState(question_.onEscape); }

    // Every key ends here, used or not, so none goes on to the host. JUCE moves the focus for a Tab left to it only
    // while something has the focus.
    bool keyPressed(const juce::KeyPress& key) override {
        if (key.isKeyCode(juce::KeyPress::tabKey)) {
            auto* const focused = getCurrentlyFocusedComponent();
            if (focused != nullptr && isParentOf(focused))
                focused->moveKeyboardFocusToSibling(!key.getModifiers().isShiftDown());
            else
                firstControl().grabKeyboardFocus();
        } else if (key.isKeyCode(juce::KeyPress::returnKey))
            exitModalState(question_.onReturn);
        else if (key.isKeyCode(juce::KeyPress::escapeKey))
            exitModalState(question_.onEscape);
        else
            page_.keyPressed(key); // the arrows, Page Up and Page Down scroll words too long for the box
        return true;
    }
    bool keyStateChanged(bool) override { return true; }

    // JUCE calls this when the on-screen keyboard comes or goes, as when the screen turns.
    void parentSizeChanged() override {
        if (!measures_.fingers)
            return;
        if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
            setKeyboard(display->logicalBounds.toNearestInt().removeFromBottom(display->keyboardInsets.getBottom()));
    }

    float getDesktopScaleFactor() const override {
        return desktopScale_ * juce::Desktop::getInstance().getGlobalScaleFactor();
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::dialogWindow);
    }

  private:
    static constexpr float kPanelCorner = JuceMenuLook::kPanelCorner;
    static constexpr int kScrollBar = 6;
    static constexpr int kWhole = 0x10000; // more than any screen

    class DialogButton final : public juce::Button {
      public:
        DialogButton(const juce::String& label, const hba::ui::MenuLook& look, const juce::Font& font, bool main)
            : Button(label), look_(look), font_(font), main_(main) {
            setMouseClickGrabsKeyboardFocus(false);
        }

        int idealWidth(const DialogMeasures& m) const {
            const float label = juce::GlyphArrangement::getStringWidth(font_, getButtonText());
            return std::max(m.leastButton, static_cast<int>(std::ceil(label)) + 2 * kLabelInset);
        }

        // The kit's framed button, and its primary one (hba::kit::TextButton).
        void paintButton(juce::Graphics& g, bool over, bool down) override {
            const auto area = getLocalBounds().toFloat();
            const float lit = over ? 1.0f : 0.0f, held = down ? 1.0f : 0.0f;
            const auto ink = juce::Colour(look_.ink), accent = juce::Colour(look_.accent);
            if (main_) {
                g.setColour(accent.withAlpha((0.16f + 0.1f * lit) * (1.0f - 0.4f * held)));
                g.fillRoundedRectangle(area, kCorner);
            }
            g.setColour(main_ ? accent.withAlpha(0.75f + 0.25f * lit) : ink.withAlpha(0.22f + 0.2f * lit));
            g.drawRoundedRectangle(area.reduced(0.5f), kCorner - 0.5f, 1.0f);
            if (ring_) {
                g.setColour(ink.withAlpha(0.55f));
                g.drawRoundedRectangle(area.reduced(2.5f), kCorner - 2.0f, 1.0f);
            }
            g.setColour(ink.withAlpha((over ? 1.0f : 0.85f) * (1.0f - 0.25f * held)));
            juce::GlyphArrangement label;
            label.addFittedText(font_, getButtonText(), area.getX(), area.getY(), area.getWidth(), area.getHeight(),
                                juce::Justification::centred, 1);
            drawStudioText(g, label, font_, getButtonText());
        }

        // The ring shows where the keyboard brought the focus, as the kit's does, and not on a box just opened.
        void focusGained(FocusChangeType cause) override {
            ring_ = cause == focusChangedByTabKey;
            Button::focusGained(cause);
        }
        void focusLost(FocusChangeType cause) override {
            ring_ = false;
            Button::focusLost(cause);
        }

      private:
        static constexpr float kCorner = 5.0f;
        static constexpr int kLabelInset = 14;
        const hba::ui::MenuLook look_;
        const juce::Font font_;
        const bool main_;
        bool ring_ = false;
    };

    // The title and message: drawn as the editor's text is, and to a screen reader the label JUCE's own box has.
    class Words final : public juce::Label {
      public:
        explicit Words(const StudioDialog& owner) : owner_(owner) {}
        void paint(juce::Graphics& g) override {
            const auto& q = owner_.question_;
            g.setColour(juce::Colour(owner_.look_.ink));
            drawStudioText(g, owner_.title_, owner_.titleFont_, q.title);
            g.setColour(juce::Colour(owner_.look_.ink).withAlpha(0.72f));
            drawStudioText(g, owner_.message_, owner_.textFont_, q.message);
        }

      private:
        const StudioDialog& owner_;
    };

    bool isMain(const StudioQuestion::Button& button) const { return button.answer == question_.onReturn; }

    juce::Component& firstControl() {
        if (field_ != nullptr)
            return *field_;
        for (std::size_t i = 0; i < buttons_.size(); ++i)
            if (isMain(question_.buttons[i]))
                return *buttons_[i];
        return *buttons_.front();
    }

    static float wrap(juce::GlyphArrangement& glyphs, const juce::Font& font, const juce::String& text, float top,
                      int width) {
        glyphs.clear();
        if (text.isEmpty())
            return top;
        glyphs.addJustifiedText(font, text, 0.0f, top + font.getAscent(), static_cast<float>(width),
                                juce::Justification::left, kLeading);
        return std::max(top + font.getHeight(), glyphs.getBoundingBox(0, -1, true).getBottom());
    }

    // Lays the box's contents out for a card of `width`, from card_'s corner, and returns the height they take: `most`
    // at most, the words scrolling where they need more.
    int layOut(int width, int most) {
        const int inner = width - 2 * measures_.padding;
        float end = wrap(title_, titleFont_, question_.title, 0.0f, inner);
        if (question_.message.isNotEmpty())
            end = wrap(message_, textFont_, question_.message, end + static_cast<float>(measures_.gap), inner);
        const int words = static_cast<int>(std::ceil(end));
        words_.setSize(inner, words);
        const int height = place(inner, words);
        const int shown = std::max(static_cast<int>(titleFont_.getHeight()), words - std::max(0, height - most));
        words_.setInterceptsMouseClicks(shown < words, false); // to scroll; else a press on them drags the box
        return shown < words ? place(inner, shown) : height;
    }

    // The words in `words` of height, then the field and the buttons.
    int place(int inner, int words) {
        auto at = card_.getPosition() + juce::Point<int>(measures_.padding, measures_.padding);
        page_.setBounds(at.x, at.y, inner + measures_.gap, words); // the scroll bar stands in the padding
        at.y += words;
        if (field_ != nullptr) {
            at.y += 2 * measures_.gap;
            field_->setBounds(at.x, at.y, inner, measures_.field);
            at.y += measures_.field;
        }
        at.y += measures_.padding;
        at.y = placeButtons(juce::Rectangle<int>(at.x, at.y, inner, measures_.button));
        return at.y + measures_.padding - card_.getY();
    }

    // Return's button stands at the right with Escape's beside it, and any other apart at the left. Where the row is
    // too narrow for them they stand one above another, Return's first. Returns where they end.
    int placeButtons(juce::Rectangle<int> row) {
        std::vector<DialogButton*> main, escape, others;
        int across = -measures_.gap;
        for (std::size_t i = 0; i < buttons_.size(); ++i) {
            const auto& asked = question_.buttons[i];
            (isMain(asked) ? main : asked.answer == question_.onEscape ? escape : others).push_back(buttons_[i].get());
            across += buttons_[i]->idealWidth(measures_) + measures_.gap;
        }
        if (across > row.getWidth()) {
            for (const auto& group : {main, others, escape})
                for (auto* button : group) {
                    button->setBounds(row);
                    row.translate(0, measures_.button + measures_.gap);
                }
            return row.getY() - measures_.gap;
        }
        const int bottom = row.getBottom();
        for (const auto& group : {main, escape})
            for (auto* button : group) {
                button->setBounds(row.removeFromRight(button->idealWidth(measures_)));
                row.removeFromRight(measures_.gap);
            }
        for (auto* button : others) {
            button->setBounds(row.removeFromLeft(button->idealWidth(measures_)));
            row.removeFromLeft(measures_.gap);
        }
        return bottom;
    }

    void componentMovedOrResized(juce::Component& host, bool, bool wasResized) override {
        if (wasResized)
            setBounds(host.getLocalBounds());
    }
    void componentBeingDeleted(juce::Component&) override { leaveHost(); }
    void leaveHost() {
        if (host_ == nullptr)
            return;
        host_->removeComponentListener(this);
        tellScreenReaders(*std::exchange(host_, nullptr));
    }

    // The view of `host` tells a screen reader of its own component's children and of one view beside them: the dialog
    // on top, of those open over it.
    static void tellScreenReaders(juce::Component& host) {
        void* view = nullptr;
        const auto& modal = *juce::ModalComponentManager::getInstance();
        for (int i = modal.getNumModalComponents(); --i >= 0;)
            if (auto* const dialog = dynamic_cast<StudioDialog*>(modal.getModalComponent(i));
                dialog != nullptr && dialog->host_ == &host && dialog->getPeer() != nullptr)
                view = dialog->getPeer()->getNativeHandle();
        juce::AccessibilityHandler::setNativeChildForComponent(host, view);
    }

    static constexpr float kLeading = 3.0f;

    const StudioQuestion question_;
    const hba::ui::MenuLook look_;
    const DialogMeasures measures_;
    DialogLook drawnIn_;
    const juce::Font titleFont_ = studioFont(hba::ui::fonts::Inter_SemiBold_ttf, measures_.title);
    const juce::Font textFont_ = studioFont(hba::ui::fonts::Inter_Regular_ttf, measures_.text);
    const juce::Font buttonFont_ = studioFont(hba::ui::fonts::Inter_Medium_ttf, measures_.text);
    juce::GlyphArrangement title_, message_;
    Words words_;
    juce::Viewport page_; // shows words_, declared before it
    std::unique_ptr<juce::TextEditor> field_;
    std::vector<std::unique_ptr<DialogButton>> buttons_;
    juce::Rectangle<int> card_, keyboard_;
    juce::Component* host_ = nullptr;
    juce::ComponentDragger dragger_;
    juce::ComponentBoundsConstrainer onScreen_;
    float desktopScale_ = 1.0f;
};

// The dialogs of one owner (an editor's model, its preset library), one open at a time: a question asked while another
// is open waits for it, so every answer is given, and one already open or waiting is not asked twice (a held Delete key
// repeats). The owner's end closes them and drops any answer still to come.
class StudioDialogs {
  public:
    // What was answered, and the name typed where one was asked for.
    using Answer = std::function<void(int button, const juce::String& name)>;

    StudioDialogs() = default;
    ~StudioDialogs() {
        *alive_ = false;
        if (open_ != nullptr)
            open_->exitModalState(0);
    }
    StudioDialogs(const StudioDialogs&) = delete;
    StudioDialogs& operator=(const StudioDialogs&) = delete;

    // `over` is the editor it is asked over, whose look it takes.
    void ask(StudioQuestion question, juce::Component* over, Answer answer) {
        const auto same = [&](const Asked& other) {
            return other.question.title == question.title && other.question.message == question.message;
        };
        if ((open_ != nullptr && same(showing_)) || std::any_of(waiting_.begin(), waiting_.end(), same))
            return;
        waiting_.push_back({std::move(question), over, std::move(answer)});
        if (open_ == nullptr)
            askNext();
    }

    void tell(const juce::String& title, const juce::String& message, juce::Component* over,
              std::function<void()> then = {}) {
        ask({title, message, {}, {{"OK", 1}}, 1, 1}, over, [then = std::move(then)](int, const juce::String&) {
            if (then)
                then();
        });
    }

    void toFront() {
        if (open_ != nullptr)
            open_->toFront(true);
    }

  private:
    struct Asked {
        StudioQuestion question;
        juce::Component::SafePointer<juce::Component> over;
        Answer answer;
    };

    static hba::ui::MenuLook lookOf(juce::Component* over) {
        if (const auto* editor = dynamic_cast<const KitModelHost*>(over))
            return editor->menuLook();
        return {0xff141417u, 0xfff3f1ecu, 0xfff3f1ecu, 0xff09090bu}; // the kit's own colours, with no product's accent
    }

    void askNext() {
        if (waiting_.empty())
            return;
        showing_ = std::move(waiting_.front());
        waiting_.pop_front();
        auto* const over = showing_.over.getComponent();
        open_ = std::make_unique<StudioDialog>(showing_.question, lookOf(over));
        open_->ask(over, juce::ModalCallbackFunction::create([this, guard = std::weak_ptr<bool>(alive_)](int button) {
                       const auto alive = guard.lock();
                       if (!alive || !*alive || open_ == nullptr)
                           return;
                       const auto name = open_->name();
                       open_->close();
                       closed_ = std::move(open_); // kept while its own callback runs
                       if (const auto answer = std::move(showing_.answer))
                           answer(button, name);
                       if (*alive && open_ == nullptr)
                           askNext();
                   }));
    }

    std::unique_ptr<StudioDialog> open_, closed_;
    Asked showing_;
    std::deque<Asked> waiting_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

} // namespace hba::host
