// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "theme.h"

#include <hba/kit/context.h>
#include <hba/kit/top_bar.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace kd::ui {

class PadFileTarget : public visage::Frame {
  public:
    PadFileTarget(Context& ctx, int pad) : ctx_(ctx), pad_(pad) {}
    bool receivesDragDropFiles() override;
    std::string dragDropFileExtensionRegex() override;
    void dragFilesEnter(const std::vector<std::string>& paths) override;
    void dragFilesExit() override;
    void dropFiles(const std::vector<std::string>& paths) override;

  protected:
    Context& ctx_;
    const int pad_;
};

class Panel : public hba::kit::Panel {
  public:
    explicit Panel(Context& context) : hba::kit::Panel(context), context_(context) {}

  protected:
    Context& context_;
};

// "0.84 s", "84 ms": a length as the list and the card show it.
std::string lengthText(double seconds);

inline void drawCross(visage::Canvas& canvas, float x, float y, float r, float thickness, unsigned colour) {
    canvas.setColor(colour);
    canvas.segment(x - r, y - r, x + r, y + r, thickness, true);
    canvas.segment(x - r, y + r, x + r, y - r, thickness, true);
}

// A sound's peaks drawn as played between `x` and `x + w`: the part [from, to) of the file (fractions), backwards when
// `reverse`, as a mirrored column per pixel, in `colour`. `gain` scales the columns (the pad's level).
void drawPeaks(visage::Canvas& canvas, const Peaks& peaks, double from, double to, bool reverse, float x, float y,
               float w, float h, unsigned colour, float gain = 1.0f);

// The map's sound card: the name, its family in its colour, its length and folder, and its waveform, in a plate at
// (x, y) `w` wide. Returns its height.
float drawSoundCard(visage::Canvas& canvas, const Context& ctx, SoundId sound, float x, float y, float w,
                    bool showStar = true);
float soundCardHeight(const Context& ctx);

// What a right-click on a sound offers, on the map and in the list: listen, pin, star, put it on a pad, and the
// operating system's own.
void showSoundMenu(Context& ctx, SoundId sound, visage::Frame& anchor, visage::Point at);

std::unique_ptr<Panel> makeStage(Context& context);
std::unique_ptr<Panel> makeDeck(Context& context);
std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context);
std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context);
hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout);

} // namespace kd::ui
