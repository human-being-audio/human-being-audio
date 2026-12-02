// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "theme.h"

#include <hba/kit/context.h>
#include <hba/kit/top_bar.h>
#include <hba/kit/voicing.h>

#include <cmath>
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
// mode, portamento or octave; MIDI bend is fixed at two semitones. Glide is the root's one-pole slide: a time
// constant, so the pitch is 63% of the way there at the glide time.
inline hba::kit::Voicing voicing() {
    hba::kit::Voicing v;
    v.glide = static_cast<int>(ParamId::glideMs);
    v.quality = static_cast<int>(ParamId::quality);
    v.glideProgress = [](float elapsed, float time) { return time > 0.0f ? 1.0f - std::exp(-elapsed / time) : 1.0f; };
    return v;
}

std::unique_ptr<Panel> makeStage(Context& context);
std::unique_ptr<Panel> makeDeck(Context& context);
std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context);
std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context);
hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout);

} // namespace tg::ui
