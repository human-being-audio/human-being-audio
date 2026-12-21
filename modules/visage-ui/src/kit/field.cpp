// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/kit/field.h>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
#if defined(__APPLE__) && TARGET_OS_IOS
#include <visage/app.h>

#include <cctype>
#endif

namespace hba::kit {

EditField::EditField(Context& context, std::string name) : visage::TextEditor(name), context_(context) {
    // The editor's own colours for Visage's text editor: a lifted well, ink text, the accent caret.
    const Theme& t = context_.theme;
    palette_.setColor(visage::TextEditor::TextEditorBackground, visage::Color(t.field));
    palette_.setColor(visage::TextEditor::TextEditorBorder, visage::Color(t.inkA(0.14f)));
    palette_.setColor(visage::TextEditor::TextEditorText, visage::Color(t.ink));
    palette_.setColor(visage::TextEditor::TextEditorDefaultText, visage::Color(t.inkA(0.35f)));
    palette_.setColor(visage::TextEditor::TextEditorCaret, visage::Color(t.accent));
    palette_.setColor(visage::TextEditor::TextEditorSelection, visage::Color(t.accentA(0.35f)));
    setPalette(&palette_);
    setTextFieldEntry();
    setSelectOnFocus(true);
    setVisible(false);
    onEnterKey() += [this] { finish(true); };
    onEscapeKey() += [this] { finish(false); };
    onTextChange() += [this] {
        if (persistent_ && commit_)
            commit_(text().toUtf8());
    };
}

void EditField::style(float designSize) {
    setFont(hba::ui::fontPx(context_.textPx(designSize), context_.displayScale(), Weight::regular));
    setBackgroundRounding(context_.px(4.0f));
    setMargin(context_.px(7.0f), 0.0f);
}

void EditField::open(visage::Frame& anchor, float x, float y, float w, float h, const std::string& text,
                     float designSize, std::function<void(const std::string&)> commit, bool commitUnchanged) {
    if (open_)
        finish(true);
    if (parent() != &anchor) {
        if (parent() != nullptr)
            parent()->removeChild(this);
        anchor.addChild(this);
    }
    persistent_ = false;
    commitUnchanged_ = commitUnchanged;
    commit_ = std::move(commit);
    style(designSize);
    setBounds(x, y, w, h);
    setText(text);
    opened_ = text;
    setVisible(true);
    setOnTop(true);
    open_ = true;
    requestKeyboardFocus();
    selectAll();
}

void EditField::keepOpen(float designSize, std::string placeholder, std::function<void(const std::string&)> changed) {
    persistent_ = true;
    commit_ = std::move(changed);
    style(designSize);
    setDefaultText(placeholder);
    setVisible(true);
    open_ = true;
}

void EditField::enter(const std::string& text) {
    setText(text);
    if (persistent_) {
        if (commit_)
            commit_(text);
    } else {
        finish(true);
    }
}

void EditField::finish(bool commit) {
    if (persistent_) {
        if (!commit) { // Escape clears a search
            setText("");
            if (commit_)
                commit_("");
        }
        return;
    }
    if (!open_)
        return;
    open_ = false;
    auto done = std::move(commit_);
    commit_ = nullptr;
    const bool allowSame = commitUnchanged_;
    commitUnchanged_ = false;
    const std::string typed = text().toUtf8();
    setVisible(false);
    showKeyboard(false);
    if (commit && done && (allowSame || typed != opened_))
        done(typed);
}

// Visage's text editor hands Tab only to the next text field, so two fields showing would hold it between them; the
// window's order moves it on from a field as from any control.
bool EditField::keyPress(const visage::KeyEvent& key) {
    if (key.keyCode() == visage::KeyCode::Tab && !key.isMainModifier())
        return false;
    return visage::TextEditor::keyPress(key);
}

void EditField::focusChanged(bool focused, bool clicked) {
    visage::TextEditor::focusChanged(focused, clicked);
    showKeyboard(focused);
    if (!focused && !persistent_)
        finish(true); // a click away keeps what was typed
}

// A touch screen has no keyboard until a field asks for one. A value (it opens on a number) asks for the keys that
// type numbers first, still one switch from letters for "1/8" or "2 Bars"; a name, for letters.
void EditField::showKeyboard([[maybe_unused]] bool shown) {
#if defined(__APPLE__) && TARGET_OS_IOS
    const auto* editor = dynamic_cast<const visage::ApplicationEditor*>(context_.window);
    visage::Window* window = editor != nullptr ? editor->window() : nullptr;
    if (window == nullptr)
        return;
    const std::string typed = text().toUtf8();
    const bool numeric = !typed.empty() && (std::isdigit(static_cast<unsigned char>(typed.front())) != 0 ||
                                            typed.front() == '-' || typed.front() == '+' || typed.front() == '.');
    const visage::Point at = positionInWindow();
    window->setTextEntry(shown, {at.x, at.y, width(), height()}, numeric);
#endif
}

} // namespace hba::kit
