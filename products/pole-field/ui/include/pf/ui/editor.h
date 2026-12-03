// SPDX-License-Identifier: AGPL-3.0-or-later
// Pole Field's editor on the studio kit: the top bar, the stage (the morph cube, the response and the z-plane, and the
// stations), the deck's pages and the macro bar, in the kit's 1280 x 800 frame.
#pragma once

#include "pf/ui/model.h"

#include <functional>
#include <memory>
#include <string>

namespace visage {
class Frame;
}
namespace hba::kit {
class Shell;
}

namespace pf::ui {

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

    // For screenshots and scripted tests: a station (0 Morph, 1 Filter, 2 Drive, 3 Sub, 4 Follow, 5 Imprint,
    // 6 Output), Motion (7, with tab 0..3 the modulators, 4 the matrix, 5 the responses) or the library (8).
    void setFocus(int focus, int tab = 0);
    // The Imprint corner (0..3) under a point in design pixels (1280 x 800), while the Imprint page shows; else -1.
    int imprintSlotAt(float designX, float designY) const;
    void renderToPng(const std::string& path, int width = kDefaultWidth, int height = kDefaultHeight);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace pf::ui
