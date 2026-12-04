// SPDX-License-Identifier: AGPL-3.0-or-later
// The Ligature editor, on the studio kit: the top bar, the stage (the song strip of sections and bridges over the
// score of the one in focus: its harmony and a piano roll per part, every note as it is sent), the deck (the page
// of whatever is in focus: what plays live, a section, a bridge, a chord's neighbourhood, a part, the groove,
// Motion, the library) and the macro bar. Visage; no JUCE.
#pragma once

#include "lg/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>
#include <string>

namespace lg::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;
inline constexpr int kMinWidth = 960;
inline constexpr int kMinHeight = 600;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    // What the deck shows: 0 perform, 1 section, 2 bridge, 3 harmony, 4..7 chords, bass, melody, arp, 8 groove,
    // 9 motion (tab 0, 1 the modulators, 2 the matrix, 3 the responses), 10 the library.
    void setFocus(int focus, int tab = 0);
    void selectChord(ItemRef item, int span);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lg::ui
