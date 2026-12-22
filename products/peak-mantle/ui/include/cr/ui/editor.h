// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Peak Mantle's editor on the studio kit: the top bar, the stage (rolling Waveform Horizon with direct ceiling
// and clip handles, live 24-band Bark masking headroom visualizer, ITU-R BS.1770-4 loudness readout, and five
// live stations), the deck's pages, and the macro bar.
#pragma once

#include "cr/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>

namespace cr::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    // For screenshots and scripted tests: a station (0 Chirp, 1 Multiband, 2 Clip, 3 Limit, 4 Output),
    // Motion (5, with tab 0..3 the modulators, 4 the matrix, 5 the responses) or the library (6).
    void setFocus(int focus, int tab = 0);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace cr::ui
