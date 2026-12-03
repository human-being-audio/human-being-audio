// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "ln/ui/model.h"

#include <functional>
#include <memory>
#include <string>

namespace visage {
class Frame;
}
namespace hba::kit {
class Shell;
}

namespace ln::ui {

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

    // For screenshots and scripted tests: focuses a station (0..7), motion (8 + tab 0..7), or library (9).
    void setFocus(int focus, int tab = 0);
    void renderToPng(const std::string& path, int width = kDefaultWidth, int height = kDefaultHeight);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ln::ui
