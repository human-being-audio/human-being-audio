// SPDX-License-Identifier: GPL-3.0-or-later
// The brand wordmark as an accessible button: its SVG drawn at the bar's scale, with its focus ring.
#pragma once

#include <hba/ui/theme.h>
#include <visage/ui.h>

#include <cmath>
#include <functional>
#include <unordered_map>

namespace hba::ui {

template <typename DrawFn>
inline void setupWordmarkButton(visage::Button& wordmark, std::function<void()> showAbout, DrawFn&& onDraw) {
    wordmark.onDraw() += std::forward<DrawFn>(onDraw);
    wordmark.onToggle() = [open = std::move(showAbout)](visage::Button*, bool) {
        if (open)
            open();
    };
    wordmark.setName("About");
    wordmark.setAcceptsKeystrokes(true);
    wordmark.onKeyPress() = [&wordmark](const visage::KeyEvent& key) {
        if (key.keyCode() != visage::KeyCode::Return && key.keyCode() != visage::KeyCode::Space)
            return false;
        wordmark.notify(false);
        return true;
    };
}

template <typename EmbeddedSvgT>
inline void drawBrandWordmark(visage::Canvas& canvas, const visage::Button& wordmark, const EmbeddedSvgT& svgAsset,
                              float aspect, float designHeight, float designX, float scale,
                              unsigned focusRingArgb = 0u) {
    const float h = designHeight * scale;
    const float w = h * aspect;
    // Cache parsed SVG drawables per embedded asset address so repaints do not re-parse XML every frame.
    // drawBrandWordmark runs exclusively on the message/UI thread.
    static std::unordered_map<const void*, visage::Svg> svgCache;
    auto it = svgCache.find(svgAsset.data);
    if (it == svgCache.end())
        it = svgCache.try_emplace(svgAsset.data, svgAsset).first;
    visage::Svg& svg = it->second;
    svg.setDimensions(static_cast<int>(std::ceil(w)), static_cast<int>(std::ceil(h)), canvas.dpiScale());
    canvas.svg(svg, designX * scale, (wordmark.height() - h) * 0.5f, w, h);
    if (focusRingArgb != 0u && wordmark.hasKeyboardFocus()) {
        canvas.setColor(focusRingArgb);
        canvas.roundedRectangleBorder(0.0f, 0.0f, wordmark.width(), wordmark.height(), 4.0f * scale, 1.0f * scale);
    }
}

} // namespace hba::ui
