// SPDX-License-Identifier: GPL-3.0-or-later
// A one-line text field in the editor's ink: for typing a precise value, a name, or a search.
#pragma once

#include "context.h"

#include <visage/widgets.h>

#include <functional>
#include <string>

namespace hba::kit {

class EditField final : public visage::TextEditor {
  public:
    explicit EditField(Context& context, std::string name = "Text");

    // Shows the field over `anchor` (frame-local pixels) with `text` selected. Enter or a click away
    // commits; Escape cancels. Set `commitUnchanged` when `text` is a fresh suggestion (e.g. saving a shape).
    void open(visage::Frame& anchor, float x, float y, float w, float h, const std::string& text, float designSize,
              std::function<void(const std::string&)> commit, bool commitUnchanged = false);
    // For a field that stays put (a search box): every keystroke reports the text.
    void keepOpen(float designSize, std::string placeholder, std::function<void(const std::string&)> changed);

    bool isOpen() const { return open_; }
    void restyle(float designSize) { style(designSize); }
    // As if `text` were typed and Return pressed (tests and the harness).
    void enter(const std::string& text);
    void finish(bool commit);
    void focusChanged(bool focused, bool clicked) override;
    bool keyPress(const visage::KeyEvent& key) override;

  private:
    void style(float designSize);
    void showKeyboard(bool shown);

    Context& context_;
    visage::Palette palette_;
    std::function<void(const std::string&)> commit_;
    std::string opened_; // the text it opened with: closing it unchanged changes nothing unless commitUnchanged_
    bool open_ = false, persistent_ = false, commitUnchanged_ = false;
};

} // namespace hba::kit
