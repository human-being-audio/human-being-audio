// SPDX-License-Identifier: AGPL-3.0-or-later
// The whole interface behind one small, Visage-free header. The plugin shell attaches it to a native view; the
// off-screen harness and the tests drive it with no window at all.
#pragma once

#include "cl/ui/model.h"

#include <functional>
#include <memory>
#include <string>

namespace visage {
class Frame;
}
namespace hba::kit {
class Shell;
}

namespace cl::ui {

// The studio canvas: every flagship editor is designed at 1280 x 800 and scales from there.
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

    // Selects what the deck shows: a station (0 groove, 1 fill, 2 lanes, 3 play, 4 slicer, 5 output), 6 motion
    // (tab 0 Motion 1, 1 Motion 2, 2 the matrix, 3 the responses) or 7 the library. On the Groove page the tab
    // picks Density, Swing or Dynamics.
    void setFocus(int focus, int tab = 0);
    // The grid shows the fill bar instead of the pattern.
    void setFillView(bool fill);

    // Draws one frame without a window and saves it.
    void renderToPng(const std::string& path, int width = kDefaultWidth, int height = kDefaultHeight);
    // The kit shell underneath: off-screen driving and the shared script runner (hba/kit/script.h).
    hba::kit::Shell& shell();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace cl::ui
