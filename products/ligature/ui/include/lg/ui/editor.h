// SPDX-License-Identifier: AGPL-3.0-or-later
// The Ligature editor, on the studio kit: the top bar, the stage (the song strip of sections and bridges over the
// score of the one in focus: its harmony and a piano roll per part, every note as it is sent), the deck (the page
// of whatever is in focus: what plays live, a section, a bridge, a chord's neighbourhood, a part, the groove,
// Motion, the library) and the macro bar. Visage; no JUCE.
#pragma once

#include "lg/ui/model.h"

#include <functional>
#include <memory>
#include <string>

namespace visage {
class Frame;
}
namespace hba::kit {
class Shell;
}

namespace lg::ui {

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

    // What the deck shows: 0 perform, 1 section, 2 bridge, 3 harmony, 4..7 chords, bass, melody, arp, 8 groove,
    // 9 motion (tab 0, 1 the modulators, 2 the matrix, 3 the responses), 10 the library.
    void setFocus(int focus, int tab = 0);
    void focusItem(ItemRef item);
    void selectChord(ItemRef item, int span);
    void setFollow(bool follow);
    void renderToPng(const std::string& path, int width = kDefaultWidth, int height = kDefaultHeight);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lg::ui
