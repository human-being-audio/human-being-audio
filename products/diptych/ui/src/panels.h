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

namespace dp::ui {

// A handle across `id` that sits where the routes play it (its ring at rest, its dot as played) and stores what puts
// it under the pointer, through the routes (Model::throughRoutes).
inline void throughRoutesX(Context& ctx, hba::kit::Graph::Handle& h, ParamId id, std::function<float(float)> unitOf,
                           std::function<float(float)> valueOf, float y) {
    h.place = [&ctx, id, unitOf, y](bool played) {
        const float v = played ? ctx.model.played(static_cast<int>(id)) : ctx.model.restParams()[id];
        return visage::Point{unitOf(v), y};
    };
    h.pick = [&ctx, id, valueOf](visage::Point unit) {
        ctx.model.set(id, ctx.model.throughRoutes(id, static_cast<double>(valueOf(unit.x))));
    };
}

class Panel : public hba::kit::Panel {
  public:
    explicit Panel(Context& context) : hba::kit::Panel(context), context_(context) {}

  protected:
    Context& context_;
};

// Diptych's voicing: the Key source's glide and the oversampling the filters and their drives run at. The glide is a
// one-pole on the note, `time` the time to come 90% of the way.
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

class Pictured;

std::unique_ptr<Panel> makeStage(Context& context, std::shared_ptr<Pictured> pictured);
// How the two filters are wired, drawn from the routing: the stage's, and in a narrow window the Circuit page's.
std::unique_ptr<visage::Frame> makeCircuitPicture(Context& context, std::shared_ptr<Pictured> pictured);
std::unique_ptr<Panel> makeDeck(Context& context, std::shared_ptr<Pictured> pictured);
std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context);
std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context);
hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout);

} // namespace dp::ui
