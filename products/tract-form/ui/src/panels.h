// The editor's parts. Each is a kit panel whose context is Tract Form's own.
#pragma once

#include "theme.h"

#include <hba/kit/context.h>
#include <hba/kit/top_bar.h>
#include <hba/kit/voicing.h>

#include <functional>
#include <memory>

namespace tf::ui {

// A frame that ticks with the editor and owns its children, seeing Tract Form's context.
class Panel : public hba::kit::Panel {
  public:
    explicit Panel(Context& context) : hba::kit::Panel(context), context_(context) {}

  protected:
    Context& context_; // the kit's, as Tract Form's
};

// Tract Form's voicing, in the kit's standard words (the Play page, the macro bar's summary).
inline hba::kit::Voicing voicing() {
    hba::kit::Voicing v;
    v.mode = static_cast<int>(ParamId::playMode);
    v.glideMode = static_cast<int>(ParamId::glideMode);
    v.glide = static_cast<int>(ParamId::glide);
    v.bend = static_cast<int>(ParamId::bendRange);
    v.octave = static_cast<int>(ParamId::octave);
    v.quality = static_cast<int>(ParamId::quality);
    return v;
}

std::unique_ptr<Panel> makeStage(Context& context); // the held waveform and the stations
std::unique_ptr<Panel> makeDeck(Context& context);  // the focused station's controls
std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context);
std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context);
hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout);

} // namespace tf::ui
