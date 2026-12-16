// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Field.h"
#include "Rail.h"
#include <hba/host/latest_render.h>
#include <algorithm>

namespace kd::ui {
class Stage final : public juce::Component {
  public:
    Stage(Browser& browser, Highlight& state);
    void paint(Canvas& g) override;
    void refresh();
    void poll();
    void refreshPlayback(Id previous);
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMagnify(const juce::MouseEvent& e, float factor) override;
    void focusGained(FocusChangeType cause) override;
    void focusLost(FocusChangeType) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void zoom(float factor);
    void zoom(float factor, XY around);
    void fit();
    XY project(Id id) const;
    Id hit(XY point) const;
    Id cursor() const { return keyboard ? key : state.hover; }
    bool showing(Visibility mask) const { return std::ranges::equal(filter, mask); }
    // The sound whose card shows, and where; none while no card does.
    Id carded() const { return card; }
    Rect cardArea() const;
    // Where the map's dots may be drawn: above the legend.
    static Rect mapArea();
    void hover(Id id);
    void reveal(Id id);
    bool ready() const { return art && completed == requested && art->source.lock().get() == browser.library(); }
    std::function<void(Id)> onHover;
    std::function<void()> onOpen;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

  private:
    Browser& browser;
    Highlight& state;
    using Data = std::shared_ptr<const Library>;
    struct Artwork : Field {
        std::shared_ptr<const Plot> plot;
        explicit Artwork(const Data& data, std::shared_ptr<const Plot> existing)
            : Field(data), plot(existing ? std::move(existing) : std::make_shared<Plot>(*data)) {}
    };
    struct Request {
        Data data;
        std::shared_ptr<const Plot> plot;
        std::vector<std::uint8_t> mask;
        Id ticket{};
    };
    struct Result {
        std::shared_ptr<const Artwork> art;
        Plot::Levels matches;
        Id ticket{};
    };
    // Only the worker touches recent. A weak source lets the browser
    // evict even a very large feature table independently of the artwork.
    std::vector<std::shared_ptr<const Artwork>> recent;
    std::shared_ptr<const Result> paintMap(const Request&);
    hba::host::LatestRender<Request, Result> artist;
    std::shared_ptr<const Artwork> art;
    std::shared_ptr<const Plot> plot;
    Plot::Levels matches;
    Id requested{}, completed{};
    const Library* drawing = nullptr;
    std::optional<Camera> camera;
    std::vector<std::uint8_t> filter;
    Dots dots;
    Id down = none, pinned = none, last = none, key = none, card = none;
    bool sliding = false, dragging = false, keyboard = false, wasNearby = false, carrying = false;
    double hoverSince = 0;
    XY origin;
    void chart(Canvas& g);
    void orbit(Canvas& g);
    void highlight(Canvas& g, Id id);
    XY transform(XY p) const;
    float radius() const;
    void step(int x, int y);
    void chooseKey(Id id);
    void showCard(Id id);
    void rings(Canvas& g);
};
} // namespace kd::ui
