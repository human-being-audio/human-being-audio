// SPDX-License-Identifier: AGPL-3.0-or-later
// Diptych's editor on the studio kit: the top bar, the stage (the two filters' responses and the circuit's, drawn
// from the formulas the engine plays, with a handle on each filter; the circuit's wiring; the stations), the deck's
// pages and the macro bar, in the kit's 1280 x 800 frame.
#pragma once

#include "dp/ui/model.h"

#include <functional>
#include <memory>
#include <string>

namespace visage {
class Frame;
}
namespace hba::kit {
class Shell;
}

namespace dp::ui {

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

    void attach(void* parentView, int width, int height);
    void detach();
    visage::Frame& rootFrame();
    void setSize(int width, int height);
    hba::kit::Shell& shell();

#if defined(__linux__)
    int eventFd() const;
    void dispatchEvents();
#endif

    // For screenshots and scripted tests: a station (0 Filter 1, 1 Filter 2, 2 Circuit, 3 Follow, 4 Output), Motion
    // (5, with tab 0..3 the modulators, 4 the matrix, 5 the responses) or the library (6).
    void setFocus(int focus, int tab = 0);
    void renderToPng(const std::string& path, int width = kDefaultWidth, int height = kDefaultHeight);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace dp::ui
