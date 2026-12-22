// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The editor's parts. Each is a kit panel whose context is Kick Stencil's own.
#pragma once

#include "theme.h"

#include <hba/kit/context.h>
#include <hba/kit/top_bar.h>
#include <hba/kit/voicing.h>

#include <functional>
#include <memory>

namespace dt::ui {

// A frame that ticks with the editor and owns its children, seeing Kick Stencil's context.
class Panel : public hba::kit::Panel {
  public:
    explicit Panel(Context& context) : hba::kit::Panel(context), context_(context) {}

  protected:
    Context& context_; // the kit's, as Kick Stencil's
};

// Kick Stencil's voicing in the kit's standard words: VOICE is how hits choke, KEYS what the keys play.
inline hba::kit::Voicing voicing() {
    hba::kit::Voicing v;
    v.mode = static_cast<int>(ParamId::chokeMode);
    v.keys = static_cast<int>(ParamId::keyTrack);
    v.quality = static_cast<int>(ParamId::quality);
    return v;
}

std::unique_ptr<Panel> makeStage(Context& context); // the hit, Sub-Link and the stations
std::unique_ptr<Panel> makeDeck(Context& context);  // the focused station's page
std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context);
std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context);
hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout);

} // namespace dt::ui
