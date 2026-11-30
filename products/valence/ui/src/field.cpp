// SPDX-License-Identifier: AGPL-3.0-or-later
#include "field.h"

namespace vl::ui {

namespace {
// The editor's own colours for Visage's text editor: a lifted black well, ink text, the accent caret.
visage::Palette& fieldPalette() {
    static visage::Palette palette = [] {
        visage::Palette p;
        p.setColor(visage::TextEditor::TextEditorBackground, visage::Color(0xff141417u));
        p.setColor(visage::TextEditor::TextEditorBorder, visage::Color(colour::inkA(0.14f)));
        p.setColor(visage::TextEditor::TextEditorText, visage::Color(colour::ink));
        p.setColor(visage::TextEditor::TextEditorDefaultText, visage::Color(colour::inkA(0.35f)));
        p.setColor(visage::TextEditor::TextEditorCaret, visage::Color(colour::accent));
        p.setColor(visage::TextEditor::TextEditorSelection, visage::Color(colour::accentA(0.35f)));
        return p;
    }();
    return palette;
}
} // namespace

EditField::EditField(Context& context, std::string name) : visage::TextEditor(name), context_(context) {
    setPalette(&fieldPalette());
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
    setFont(hba::ui::fontPx(context_.px(designSize), Weight::regular));
    setBackgroundRounding(context_.px(4.0f));
    setMargin(context_.px(7.0f), 0.0f);
}

void EditField::open(visage::Frame& anchor, float x, float y, float w, float h, const std::string& text,
                     float designSize, std::function<void(const std::string&)> commit) {
    if (open_)
        finish(true);
    if (parent() != &anchor) {
        if (parent() != nullptr)
            parent()->removeChild(this);
        anchor.addChild(this);
    }
    persistent_ = false;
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
    const std::string typed = text().toUtf8();
    setVisible(false);
    if (commit && done && typed != opened_)
        done(typed);
}

void EditField::focusChanged(bool focused, bool clicked) {
    visage::TextEditor::focusChanged(focused, clicked);
    if (!focused && !persistent_)
        finish(true); // a click away keeps what was typed
}

} // namespace vl::ui
