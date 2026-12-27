// SPDX-License-Identifier: GPL-3.0-or-later
// What a host and the studio's tools drive in every product's editor: its window (attach, detach, size and, on
// Linux, the event loop), a picture of it, and the kit Shell underneath for the shared script runner. A product's
// Editor derives from EditorBase and binds the Shell its implementation owns; the pages, the focus and anything else
// it offers stay its own. Light on purpose: a plug-in includes it without Visage's headers.
#pragma once

#include <functional>
#include <string>

namespace visage {
class Frame;
class PopupMenu;
}

namespace hba::ui {
struct MenuLook;
}

namespace hba::kit {

class Shell;

class EditorBase {
  public:
    EditorBase(const EditorBase&) = delete;
    EditorBase& operator=(const EditorBase&) = delete;

    void attach(void* parentView, int width, int height);
    void detach();
    void setSize(int width, int height);
    visage::Frame& rootFrame();

#if defined(__linux__)
    int eventFd() const;
    void dispatchEvents();
#endif

    // Draws the editor off-screen and writes it as a PNG: at its default size, or at `width` x `height`.
    void renderToPng(const std::string& path);
    void renderToPng(const std::string& path, int width, int height);
    int defaultWidth() const noexcept { return defaultWidth_; }
    int defaultHeight() const noexcept { return defaultHeight_; }
    // An editor with a deck under its stage can put the deck away: the stage and whatever is placed under the deck
    // close up, and the design is heightWithoutDeck() tall. What an iPad app shows above its playing surface
    // (hba/host/editor_dock.h). An editor without a deck stays whole.
    void showDeck(bool shown);
    // Called when the player opens a page while the deck is away, for whoever put it away to show it.
    void onDeckWanted(std::function<void()> wanted);
    int heightWithoutDeck() const;
    // Whether the product has a narrow layout and fingers to play it: what an area too small for the design shows
    // (hba::ui::partShown).
    bool hasColumn() const;
    // How far the window's own controls reach in from the editor's top-left corner, in logical pixels (an iPad
    // window's close and resize buttons): the narrow layout's top bar starts after them.
    void setCornerInset(float logicalPixels);

    // A menu the plug-in opens on one of the editor's controls, as every other (hba::kit::Context::showMenu).
    void showMenu(visage::PopupMenu& menu, visage::Frame& anchor);
    // The look of those menus, for one the plug-in opens in a window of its own (hba/host/juce_menu.h).
    hba::ui::MenuLook menuLook() const;

    // The kit shell underneath, for the shared script runner (hba/kit/script.h).
    Shell& shell();

  protected:
    EditorBase(int defaultWidth, int defaultHeight) noexcept
        : defaultWidth_(defaultWidth), defaultHeight_(defaultHeight) {}
    // A product's editor detaches in its own destructor, while the Shell it owns still exists.
    ~EditorBase() = default;

    // Once, from the product's constructor, as soon as its Shell exists.
    void bind(Shell& shell) noexcept { shell_ = &shell; }

  private:
    Shell* shell_ = nullptr;
    int defaultWidth_;
    int defaultHeight_;
};

} // namespace hba::kit
