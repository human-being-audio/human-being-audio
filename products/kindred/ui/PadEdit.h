// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Design.h"
#include <algorithm>
#include <hba/host/latest_render.h>

namespace kd::ui {
struct Parameter final : Navigable<juce::Slider> {
    void paint(Canvas&) override;
    Colour tint = ink;
    bool continuing = false, dragging = false;
};

class PadEdit final : public juce::Component {
  public:
    PadEdit(Browser&, Sampler&);
    void setListening(bool enabled);
    void cancelAudition();
    void watch(Parameter&);
    void audition(EditCue, bool held, Id pointIndex = none);
    void showPad(Id i, bool envelope, Colour);
    void poll(float progress);
    bool editing() const { return handle != none || std::ranges::any_of(values, &Parameter::dragging); }
    bool ready() const { return !pending && audio.source && print && print->id == generation; }
    void paint(Canvas&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void selectPoint(Id);
    Id point() const { return selected; }
    std::function<void()> shapeChanged;

  private:
    struct Request {
        std::uint64_t id{};
        PadAudio audio;
        Pad pad;
        Id first{}, end{}, keyUp{};
        bool envelope{}, logScale{}, matched{};
        Colour tint;
    };
    struct Print {
        std::uint64_t id;
        Id first{}, last{};
        PadPrint wave;
        bool logScale{};
        juce::Image source, processed;
    };
    Browser& browser;
    Sampler& sampler;
    bool listening = false, monitoring = false;
    void finishAudition();
    Id slot = none, selected{};
    bool env = false, db = true, dragged = false;
    bool pending = false, matched = false;
    Text digest;
    Colour accent = ink;
    PadAudio audio;
    Pad pad;
    Bounds bounds{};
    Id origin{}, keyUp{}, releaseEnd{}, extent{}, first{}, last{};
    Id handle = none;
    float progress = -1;
    XY dragOffset{}, previous{};
    PlayRegion loopOrigin{};
    float grabX{};
    Rect marker(Id index) const;
    Rect loopGrip() const;
    bool loopFitsTrim() const { return bounds.loopIn == bounds.start && bounds.loopOut == bounds.end; }
    std::array<XY, AmpShape::capacity> labels{};
    XY hover{-1, -1};
    std::uint64_t generation{}, firstCompatible{};
    bool showingPrint() const {
        return !pending && print && print->first == first && print->last == last && print->logScale == db;
    }
    void collectPrint();
    std::shared_ptr<const Print> print;
    hba::host::LatestRender<Request, Print> worker;
    std::array<Parameter, 9> values;
    Segments warp, shape;
    Action minus, plus, attack, fit, scale, add, remove, hold, reset;
    void submit();
    void updateControls();
    bool write(Pad next, bool continuous = false);
    bool moveMarker(Id index, double time, bool continuous);
    void mode(bool multi);
    void insert(Id index, float part);
    void erase();
    void zoom(double factor, double pivot);
    void pan(float x);
    float x(double frame) const;
    double frame(float px) const;
    void drawCurve(Canvas&);
    void drawWave(Canvas&);
    void drawMarks(Canvas&);
    void drawRuler(Canvas&);
    void gesture(XY where);
    Id hit(XY where) const;
    struct Knot {
        double frame;
        float level, bend;
    };
    std::array<Knot, AmpShape::capacity> knots{};
    Id count{};
    void layoutCurve();
    XY bendPoint(Id i) const;
    void placeLabels();
    bool canBend(Id i) const;
};
} // namespace kd::ui
