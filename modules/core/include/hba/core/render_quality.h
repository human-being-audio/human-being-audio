// SPDX-License-Identifier: GPL-3.0-or-later
// The Quality a product plays at when the host renders offline (a bounce, an export). A product's Quality is a
// choice of steps, lowest first (its oversampling); the player picks a step for rendering, "On render" beside the
// Quality in the voicing, kept in the session. While the host renders offline the engine plays that step when it is
// above the live one, and the live step otherwise: a bounce never plays below what was heard.
#pragma once

namespace hba::core {

// "As live": rendering plays the live step.
inline constexpr int kRenderAsLive = -1;

// The step the engine prepares at: `onRender` while the host renders offline and it is above `live`, else `live`.
constexpr int renderedQuality(int live, int onRender, bool offline) noexcept {
    return offline && onRender > live ? onRender : live;
}

// The on-render choice as the voicing offers it with the live step at `live`: "As live" first (0), then each step
// above it. Returns the position of `onRender` in that list, 0 when it is not above the live step.
constexpr int renderChoicePosition(int live, int onRender) noexcept { return onRender > live ? onRender - live : 0; }

// ... and the step a pick at `position` in that list stores.
constexpr int renderChoiceStep(int live, int position) noexcept {
    return position <= 0 ? kRenderAsLive : live + position;
}

} // namespace hba::core
