// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "theme.h"

#include <hba/kit/context.h>
#include <hba/kit/top_bar.h>
#include <hba/kit/voicing.h>

#include <cmath>
#include <functional>
#include <memory>

namespace pv::ui {

class Panel : public hba::kit::Panel {
  public:
    explicit Panel(Context& context) : hba::kit::Panel(context), context_(context) {}

  protected:
    Context& context_;
};

// The standard voicing, as far as an effect has it: the chord's glide (a one-pole on pitch, 90% of the way in the
// glide time), its octave, and the grit's oversampling.
inline hba::kit::Voicing voicing() {
    hba::kit::Voicing v;
    v.glide = static_cast<int>(ParamId::glideMs);
    v.octave = static_cast<int>(ParamId::octave);
    v.quality = static_cast<int>(ParamId::quality);
    v.glideProgress = [](float elapsed, float time) {
        return time > 0.0f ? 1.0f - std::pow(0.1f, elapsed / time) : 1.0f;
    };
    return v;
}

std::unique_ptr<Panel> makeStage(Context& context);
std::unique_ptr<Panel> makeDeck(Context& context);
std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context);
std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context);
hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout);

} // namespace pv::ui
