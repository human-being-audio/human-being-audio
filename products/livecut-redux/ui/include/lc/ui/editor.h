// SPDX-License-Identifier: GPL-3.0-or-later
// The whole interface behind one small, Visage-free header. The plugin shell attaches it to a native view;
// the off-screen harness and the tests drive it with no window at all.
#pragma once

#include "lc/ui/model.h"

#include <functional>
#include <memory>
#include <string>

namespace visage {
class Frame;
}
namespace hba::kit {
class Shell;
}

namespace lc::ui {

// The studio canvas: every kit editor is designed at 1280 x 800 and scales from there.
inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;
inline constexpr int kMinWidth = 960;
inline constexpr int kMinHeight = 600;

class Editor {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();
    Editor(const Editor&) = delete;
    Editor& operator=(const Editor&) = delete;

    // `parentView` is the host's native view (an NSView* on macOS).
    void attach(void* parentView, int width, int height);
    void detach();
    visage::Frame& rootFrame();
    void setSize(int width, int height);

#if defined(__linux__)
    int eventFd() const;
    void dispatchEvents();
#endif

    // Selects what the deck shows: a station (0 Phrase, 1 Cut, 2 Shape, 3 Glitch, 4 Impact, 5 Texture, 6 Resonance,
    // 7 Output) with its tab (Cut: the procedure 0..5, -1 the one that plays; Impact, Texture, Resonance: their
    // tabs), 8 Motion (tab: Mod 1, Mod 2, the matrix, the responses) or 9 the library.
    void setFocus(int focus, int tab = 0);

    // Draws one frame without a window and saves it.
    void renderToPng(const std::string& path, int width = kDefaultWidth, int height = kDefaultHeight);
    // The kit shell underneath: off-screen driving and the shared script runner (hba/kit/script.h).
    hba::kit::Shell& shell();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lc::ui
