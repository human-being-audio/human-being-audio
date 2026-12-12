// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "deck.h"
#include "engine/Performance.h"

namespace lc::ui {
inline bool performanceOn(const Context& ctx) { return choiceOf(ctx, ParamId::gesture) > 0; }
inline bool tapeSplice(const Context& ctx) {
    return procedureOf(ctx) == Procedure::tape &&
           choiceOf(ctx, ParamId::tapeLayout) == static_cast<int>(TapeLayout::splice);
}
inline bool fourBarGrid(const Context& ctx) {
    return performanceOn(ctx) || procedureOf(ctx) == Procedure::flip || tapeSplice(ctx);
}
constexpr int kGestures = static_cast<int>(choices::gestures.size()) - 1;
void switchPlayer(Context&, bool on);
void selectGesture(Context&, int index);
void cycleBeat(Context&, int beat);
std::string beatName(const Context&, int beat);
void drawPerformance(visage::Canvas&, const Context&, const PhraseLayout&, const PhrasePicture&);
std::unique_ptr<Page> performancePage(Context&, livecut::engine::Gesture classic = livecut::engine::Gesture::phrase,
                                      bool local = false);
void tickWrite(Context&);
} // namespace lc::ui
