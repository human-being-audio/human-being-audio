// SPDX-License-Identifier: AGPL-3.0-or-later
// Aperture's editor on the studio kit: the top bar, the stage (the Space Envelope picture combining Dark Velvet
// Noise and the 8-line Kronecker FDN, an interactive 3D Virtual Chamber with live Doppler wall ripples and
// Choke/Freeze doors, and five live stations), the deck's pages and the macro bar.
#pragma once

#include "ap/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>

namespace ap::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;
inline constexpr int kMinWidth = 960;
inline constexpr int kMinHeight = 600;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    // For screenshots and scripted tests: a station (0 Envelope, 1 Space, 2 Shimmer, 3 Tone, 4 Output),
    // Motion (5, with tab 0..3 the modulators, 4 the matrix, 5 the responses) or the library (6).
    void setFocus(int focus, int tab = 0);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ap::ui
