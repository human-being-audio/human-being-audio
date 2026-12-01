// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "vl/ui/model.h"

#include <functional>
#include <memory>
#include <string>

namespace visage {
class Frame;
}
namespace hba::kit {
class Shell;
}

namespace vl::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;
inline constexpr int kMinWidth = 960;
inline constexpr int kMinHeight = 600;

class Editor {
  public:
    Editor(Model& model, std::function<void()> showAbout);
    ~Editor();
    Editor(const Editor&) = delete;
    Editor& operator=(const Editor&) = delete;

    void attach(void* parentView, int width, int height);
    void detach();
    void setSize(int width, int height);
    visage::Frame& rootFrame();

#if defined(__linux__)
    int eventFd() const;
    void dispatchEvents();
#endif

    // Selects what the lower deck shows (see Focus in the UI theme); `tab` picks the source or motion tab.
    void setFocus(int focus, int tab = 0);

    void renderToPng(const std::string& path, int width = kDefaultWidth, int height = kDefaultHeight);

    // Off-screen test driving (used by vl-ui-snapshot scripts; no window is involved).
    enum class Pointer { move, down, drag, up, doubleClick, wheel };
    void openOffscreen(int width = kDefaultWidth, int height = kDefaultHeight);
    void advance(int ticks, float dtSeconds = 1.0f / 60.0f);
    void pointer(Pointer phase, float designX, float designY, bool shift = false, float wheel = 0.0f);
    // Types into a text field and presses Return: the one open over a control if there is one, else the
    // first visible field (the preset search). False if none is showing.
    bool typeText(const std::string& text);
    // Held for the scripted pointer events that follow: the Alt modifier, and the right button.
    void setPointerState(bool alt, bool rightButton);
    void capture(const std::string& path);
    // Ticks and draws `frames` frames off-screen; returns the mean wall time of one, in milliseconds.
    double measureFrame(int frames);
    // The kit shell underneath, for the shared script runner (hba/kit/script.h).
    hba::kit::Shell& shell();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace vl::ui
