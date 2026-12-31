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

namespace tl::ui {

class Panel : public hba::kit::Panel {
  public:
    explicit Panel(Context& context) : hba::kit::Panel(context), context_(context) {}

  protected:
    Context& context_;
};

inline hba::kit::Voicing voicing() {
    hba::kit::Voicing v;
    v.glide = static_cast<int>(ParamId::glide);
    v.quality = static_cast<int>(ParamId::quality);
    v.glideProgress = [](float seconds, float time) {
        if (!(time > 1.0e-6f))
            return 1.0f;
        return 1.0f - std::exp(-seconds * static_cast<float>(kFollowerTimeConstants) / time);
    };
    return v;
}

std::unique_ptr<Panel> makeLinks(Context& ctx);
void addLink(Context& ctx, visage::Frame& anchor, int source);
std::unique_ptr<visage::Frame> makeTraces(Context& context);
std::unique_ptr<visage::Frame> makeShapes(Context& context);
std::unique_ptr<Panel> makeStage(Context& context);
std::unique_ptr<Panel> makeDeck(Context& context);
std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context);
std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context);
hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout);

} // namespace tl::ui
