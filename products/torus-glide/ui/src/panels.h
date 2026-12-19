// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "theme.h"

#include "tg/manifold.h"

#include <hba/kit/context.h>
#include <hba/kit/top_bar.h>
#include <hba/kit/voicing.h>

#include <functional>
#include <memory>

namespace tg::ui {

class Panel : public hba::kit::Panel {
  public:
    explicit Panel(Context& context) : hba::kit::Panel(context), context_(context) {}

  protected:
    Context& context_;
};

// The standard voicing, as far as Torus Glide has it: its five voices are the manifold's, so there is no voice
// mode, portamento or octave, and MIDI bend (two semitones until an RPN 0 sets it) has no parameter. The kit hands
// glideProgress Key Glide's own units, milliseconds.
inline hba::kit::Voicing voicing() {
    hba::kit::Voicing v;
    v.glide = static_cast<int>(ParamId::glideMs);
    v.quality = static_cast<int>(ParamId::quality);
    v.glideProgress = [](float elapsedMs, float glideMs) {
        return static_cast<float>(manifold::glideProgress(elapsedMs, glideMs));
    };
    return v;
}

std::unique_ptr<Panel> makeStage(Context& context);
std::unique_ptr<Panel> makeDeck(Context& context);
std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context);
std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context);
hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout);

} // namespace tg::ui
