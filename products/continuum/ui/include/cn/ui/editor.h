// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "cn/ui/model.h"

#include <functional>
#include <memory>
#include <string>

namespace visage {
class Frame;
}
namespace hba::kit {
class Shell;
}

namespace cn::ui {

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

    void setFocus(int focus, int tab = 0);
    void renderToPng(const std::string& path, int width = kDefaultWidth, int height = kDefaultHeight);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace cn::ui
