// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Roll.h"

namespace afterbar {
struct Recording {
    using String = juce::String;
    Capture::Trace trace;
    float pulse = 0;
    float peak = 0;
    bool live = false;
    bool active() const { return trace.bars > 0; }
    juce::Colour colour() const { return live ? juce::Colour(0xffff7168) : juce::Colour(0xffffb46a); }
    void update(Capture& capture) {
        if (capture.state() == State::idle) {
            if (active())
                *this = {};
            return;
        }
        capture.trace(trace);
        peak = capture.inputPeak();
        live = trace.ticks > 0 || capture.state() == State::recording;
        pulse = .5f + .5f * float(std::sin(juce::Time::getMillisecondCounterHiRes() * .0062831853));
    }
    String waiting() const {
        if (trace.remaining <= 0)
            return trace.leadBars >= 0 ? "Starting recording" : "Waiting for host playback";
        return "Starts in " + String(trace.remaining) + (trace.remaining == 1 ? " beat" : " beats");
    }
    String position() const {
        if (!live)
            return waiting();
        int bar = trace.grid.ticks();
        return "Bar " + String(std::min(trace.bars, trace.ticks / bar + 1)) + " of " + String(trace.bars) +
               "     /     Beat " + String(1 + (trace.ticks % bar) / (bar / trace.grid.numerator));
    }
    String signal() const {
        if (!live)
            return String(trace.bars) + (trace.bars == 1 ? " bar" : " bars");
        if (trace.audio)
            return peak > silenceThreshold ? "Peak   " + String(juce::Decibels::gainToDecibels(peak), 1) + " dBFS"
                                           : "No audio yet";
        return trace.notes.empty()
                   ? "No notes yet"
                   : noteCount(trace.notes.size()) + "     /     Velocity " + String(trace.notes.back().note.velocity);
    }
    bool silent() const { return live && (trace.audio ? peak <= silenceThreshold : trace.notes.empty()); }
    String guidance() const {
        if (!live)
            return "Esc cancels.";
        if (silent())
            return trace.audio ? "Check the source and input monitoring." : "Check MIDI routing to Afterbar.";
        return "Keep the transport running.";
    }
    String timeLeft() const {
        double seconds = (trace.bars * trace.grid.ticks() - trace.ticks) * 60. / (trace.grid.bpm * resolution);
        return String(seconds, 1) + " s left";
    }
    void button(juce::TextButton& b, bool compact) const {
        using namespace juce;
        if (!active()) {
            b.setColour(TextButton::buttonColourId, compact ? paper : accent);
            b.setColour(TextButton::textColourOffId, compact ? ink : ground);
            if (compact)
                b.setButtonText("Arm");
            b.setTooltip("Start recording on the next downbeat.");
            return;
        }
        b.setTooltip("Cancel recording and keep the previous clip.");
        String state = live ? "REC" : "Armed";
        b.setButtonText(compact ? state : state + "     /     Cancel");
        b.setColour(TextButton::buttonColourId, colour().interpolatedWith(ground, (1 - pulse) * (live ? .21f : .37f)));
        b.setColour(TextButton::textColourOffId, ground);
    }
    void plot(juce::Graphics& g, juce::Rectangle<int> area, int lane = -1) const {
        using namespace juce;
        Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(area);
        const int x = area.getX(), y = area.getY(), w = area.getWidth(), h = area.getHeight();
        bool small = h < 48;
        float progress = trace.progress();
        float head = x + w * progress;
        auto col = colour();
        g.setColour(col.withAlpha(.085f));
        g.fillRect(float(x), float(y), w * progress, float(h));
        if (!small) {
            int beats = trace.grid.numerator;
            for (int i = 0; i < trace.bars; ++i) {
                int start = x + i * w / trace.bars;
                g.setColour(line.brighter(.1f));
                g.fillRect(start, y, 1, h);
                if (w / trace.bars > 35)
                    label(g, String(i + 1), {start + 6, y, 34, 20}, 12, muted);
                if (!live || w / trace.bars / beats < 9)
                    continue;
                g.setColour(line);
                for (int j = 1; j < beats; ++j)
                    g.fillRect(x + (i * beats + j) * w / (trace.bars * beats), y + 20, 1, h - 20);
            }
        }
        auto plot = area.withTrimmedTop(small ? 0 : 19);
        if (trace.audio) {
            int mid = plot.getCentreY();
            int offset = small ? 0 : plot.getHeight() / 4;
            g.setColour(quiet.withAlpha(.55f));
            g.fillRect(x, mid - offset, w, 1);
            g.fillRect(x, mid + offset, w, 1);
            constexpr int bins = Capture::Trace::columns;
            for (int pixel = 0; pixel < w && x + pixel < head; ++pixel) {
                float l = 0, r = 0;
                int first = pixel * bins / w, last = std::min(bins, std::max(first + 1, (pixel + 1) * bins / w));
                for (int i = first; i < last; ++i) {
                    l = std::max(l, trace.envelope[i].left);
                    r = std::max(r, trace.envelope[i].right);
                }
                auto draw = [&](int centre, float amp) {
                    if (amp <= silenceThreshold)
                        return;
                    float extent = std::max(.8f, (small ? .49f : .235f) * plot.getHeight() * std::min(1.f, amp));
                    g.setColour(col);
                    g.drawVerticalLine(x + pixel, centre - extent, centre + extent);
                };
                if (small)
                    draw(mid, std::max(l, r));
                else {
                    draw(mid - offset, l);
                    draw(mid + offset, r);
                }
            }
        } else {
            auto matches = [lane](auto& n) { return lane < 0 || n.lane < 0 || n.lane == lane; };
            int hi = 0, lo = 127;
            for (auto& n : trace.notes)
                if (matches(n)) {
                    hi = std::max(hi, n.note.pitch);
                    lo = std::min(lo, n.note.pitch);
                }
            float dy = std::min(small ? 3.f : 12.f, float(plot.getHeight()) / (hi - lo + 1));
            const float dx = w / float(trace.bars * trace.grid.ticks());
            for (auto& hit : trace.notes)
                if (matches(hit)) {
                    auto& n = hit.note;
                    auto cy = plot.getCentreY() + (.5f * (hi + lo) - n.pitch) * dy;
                    float thickness = std::max(2.f, dy * .8f);
                    g.setColour(col.withAlpha(.60f + n.velocity * .4f / 127));
                    g.fillRoundedRectangle(x + dx * n.tick, cy - thickness * .5f, std::max(2.f, n.length * dx - .8f),
                                           thickness, 1.f);
                }
        }
        if (live) {
            g.setColour(col);
            g.fillRect(head - 1, float(y), 2.f, float(h));
            if (!small) {
                Path cursor;
                cursor.addTriangle(head - 5, y, head + 5, y, head, y + 7);
                g.fillPath(cursor);
            }
        }
    }
    void paint(juce::Graphics& g, juce::Rectangle<int> box, String target, int lane = -1) const {
        using namespace juce;
        const bool small = box.getHeight() < 80;
        const int x = box.getX(), y = box.getY(), w = box.getWidth();
        g.setColour(ground);
        g.fillRoundedRectangle(box.toFloat(), 4);
        auto col = colour();
        g.setColour(col.withAlpha(live ? .12f : .05f + .08f * pulse));
        g.fillRoundedRectangle(box.toFloat(), 4);
        g.setColour(col.withAlpha(live ? 1.f : .45f + .55f * pulse));
        g.drawRoundedRectangle(box.toFloat().reduced(.85f), 4, 1.5f);
        int cy = y + (small ? 10 : 20);
        g.setColour(col.withAlpha(.17f * pulse));
        g.fillEllipse(float(x + 15) - (6 + pulse * 4), cy - (6 + pulse * 4), 12 + pulse * 8, 12 + pulse * 8);
        g.setColour(col);
        g.fillEllipse(float(x + 11), float(cy - 4), 8, 8);
        label(g, live ? "REC" : "ARMED", {x + 25, cy - 10, 59, 20}, small ? 12 : 15, col, true);
        if (small) {
            label(g, live ? String(int(trace.progress() * 100)) + "%" : target, {x + 73, cy - 9, w - 82, 18}, 12, ink,
                  true, Justification::centredRight);
            plot(g, box.reduced(5, 3).withTrimmedTop(16), lane);
        } else {
            label(g, target, {x + 92, cy - 13, w / 3 - 98, 26}, 16, ink, true);
            label(g, position(), {x + w / 3, cy - 14, w / 3, 28}, 18, ink, true, Justification::centred);
            label(g, signal(), {x + 2 * w / 3, cy - 12, w / 3 - 18, 24}, 15, live ? col : muted, true,
                  Justification::centredRight);
            if (!live && trace.leadBars >= 0) {
                if (trace.remaining > 0) {
                    int beats = trace.grid.numerator;
                    int elapsed = trace.leadBars * beats - trace.remaining;
                    int current = elapsed % beats;
                    int span = std::min((w - 96) / beats, 74);
                    int mid = box.getCentreY() + 12;
                    for (int i = 0; i < beats; ++i) {
                        float centre = box.getCentreX() + (i - (beats - 1) * .5f) * span;
                        bool now = current == i;
                        float radius = now ? 15.f : 5.f;
                        g.setColour(col.withAlpha(now ? 1.f : i < current ? .58f : .17f));
                        g.fillEllipse(centre - radius, mid - radius, 2 * radius, 2 * radius);
                        if (now)
                            label(g, String(i + 1), {int(centre) - 15, mid - 15, 30, 30}, 17, ground, true,
                                  Justification::centred);
                    }
                    label(g, "Count-in    /    Bar " + String(1 + elapsed / beats) + " of " + String(trace.leadBars),
                          {x, mid - 54, w, 28}, 16, ink, true, Justification::centred);
                    label(g, trace.remaining <= beats ? "Play on the next downbeat" : "One more bar after this one",
                          {x, mid + 25, w, 27}, 16, muted, false, Justification::centred);
                }
                return;
            }
            plot(g, box.reduced(12, 7).withTrimmedTop(34));
            if (!live)
                label(g, trace.remaining > 0 ? "Recording begins on the next downbeat." : "Press Play in your DAW.",
                      box.withTrimmedTop(52), 17, muted, false, Justification::centred);
        }
    }
};
} // namespace afterbar
