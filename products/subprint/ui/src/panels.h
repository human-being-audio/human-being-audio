// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "ln/dsp_law.h"
#include "theme.h"

#include <hba/kit/context.h>
#include <hba/kit/top_bar.h>
#include <hba/kit/voicing.h>

#include <functional>
#include <memory>

namespace ln::ui {

class Panel : public hba::kit::Panel {
  public:
    explicit Panel(Context& context) : hba::kit::Panel(context), context_(context) {}

  protected:
    Context& context_;
};

inline hba::kit::Voicing voicing() {
    hba::kit::Voicing v;
    v.mode = static_cast<int>(ParamId::playMode);
    v.glideMode = static_cast<int>(ParamId::glideMode);
    v.glide = static_cast<int>(ParamId::glide);
    v.bend = static_cast<int>(ParamId::bendRange);
    v.octave = static_cast<int>(ParamId::octave);
    v.quality = static_cast<int>(ParamId::quality);
    v.glideProgress = [](float sec, float time) { return law::glideProgress(sec, time); };
    return v;
}

std::unique_ptr<Panel> makeStage(Context& context);
std::unique_ptr<Panel> makeDeck(Context& context);
std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context);
std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context);
hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout);

} // namespace ln::ui
