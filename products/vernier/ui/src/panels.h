// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "theme.h"

#include <hba/kit/context.h>
#include <hba/kit/graph.h>
#include <hba/kit/top_bar.h>
#include <hba/kit/voicing.h>

#include <cmath>
#include <functional>
#include <memory>

namespace vn::ui {

class Panel : public hba::kit::Panel {
  public:
    explicit Panel(Context& context) : hba::kit::Panel(context), context_(context) {}

  protected:
    Context& context_;
};

// Standard HBA instrument voicing layout.
inline hba::kit::Voicing voicing() {
    hba::kit::Voicing v;
    v.mode = static_cast<int>(ParamId::voiceMode);
    v.glideMode = static_cast<int>(ParamId::glideMode);
    v.glide = static_cast<int>(ParamId::glideMs);
    v.bend = static_cast<int>(ParamId::bendRange);
    v.octave = static_cast<int>(ParamId::octave);
    v.refPitch = static_cast<int>(ParamId::refPitch);
    v.quality = static_cast<int>(ParamId::quality);
    v.glideProgress = [](float seconds, float time) {
        if (!(time > 1.0e-6f))
            return 1.0f;
        return 1.0f - std::exp(-2.302585f * seconds / time);
    };
    return v;
}

std::unique_ptr<Panel> makeStage(Context& context);
std::unique_ptr<Panel> makeDeck(Context& context);
// The filter's Frequency and Morph as one handle on its response: across, where the model's main resonance sits.
hba::kit::Graph::Handle zPlaneHandle(Context& context);
std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context);
std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context);
hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout);

} // namespace vn::ui
