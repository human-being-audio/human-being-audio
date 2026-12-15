// SPDX-License-Identifier: GPL-3.0-or-later
// For tests: one edit of each kind a session keeps beside the parameters, made through a plug-in's model as its editor
// makes them, and what of them a model holds. A matrix route with a bent response (and a second source, where the
// product's routes carry one), a Motion curve and a macro's name.
#pragma once

#include <hba/kit/model.h>

#include <string>
#include <vector>

namespace hba::host {

// What editModel made; -1 for a kind the model has none of.
struct ModelEdits {
    int slot = -1;
    hba::kit::Route route{};
    int curve = -1;
    hba::dsp::Curve shape{};
    int macro = -1;
    std::string name;
};

// The last matrix slot, the last Motion curve and the last macro, each as an editor sets it in one undo step.
inline ModelEdits editModel(hba::kit::Model& model) {
    ModelEdits edits;
    const auto destinations = model.destinations();
    if (model.routeSlots() > 0 && model.sourceCount() > 1 && !destinations.empty()) {
        edits.slot = model.routeSlots() - 1;
        edits.route.source = 1;
        edits.route.dest = destinations.back();
        edits.route.amount = -0.375f;
        edits.route.map.count = 3;
        edits.route.map.points[0] = {.x = 0.0f, .y = 0.0f};
        edits.route.map.points[1] = {.x = 0.5f, .y = 0.25f, .tension = 0.5f};
        edits.route.map.points[2] = {.x = 1.0f, .y = 1.0f};
        if (model.routesVia() && model.sourceCount() > 2)
            edits.route.via = model.sourceCount() - 1;
        model.beginMatrixEdit();
        model.setRoute(edits.slot, edits.route);
        model.endMatrixEdit();
    }
    if (model.curveCount() > 0) {
        edits.curve = model.curveCount() - 1;
        edits.shape.count = 3;
        edits.shape.points[0] = {.x = 0.0f, .y = 0.0f};
        edits.shape.points[1] = {.x = 0.5f, .y = 1.0f, .tension = 0.5f};
        edits.shape.points[2] = {.x = 0.75f, .y = 0.25f, .segment = hba::dsp::Segment::hold};
        model.setCurveSingleStep(edits.curve, edits.shape);
    }
    if (model.macroCount() > 0) {
        edits.macro = model.macroCount() - 1;
        edits.name = "Round Trip";
        model.setMacroName(edits.macro, edits.name);
    }
    return edits;
}

// Each of `edits` the model does not hold, named as a player would; empty when it holds them all.
inline std::vector<std::string> missingEdits(const hba::kit::Model& model, const ModelEdits& edits) {
    std::vector<std::string> missing;
    if (edits.slot >= 0 && !(model.route(edits.slot) == edits.route))
        missing.push_back("the matrix route in slot " + std::to_string(edits.slot + 1));
    if (edits.curve >= 0 && !(model.curve(edits.curve) == edits.shape))
        missing.push_back("the curve of " + model.curveName(edits.curve));
    if (edits.macro >= 0 && model.macroName(edits.macro) != edits.name)
        missing.push_back("macro " + std::to_string(edits.macro + 1) + "'s name");
    return missing;
}

} // namespace hba::host
