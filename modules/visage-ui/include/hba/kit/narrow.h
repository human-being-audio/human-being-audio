// SPDX-License-Identifier: GPL-3.0-or-later
// An editor in a window narrower than hba::ui::kNarrowBelow with fingers. Nothing in it scrolls, so nothing slides
// under a finger that is on a control: the top bar and the stations' tabs keep one row each, and the page open is
// turned in leaves (leaves.h) under or beside its picture. Every page ends with the same two groups, the macros and
// the modulation sources, which are the editor's own frames moved there, never copies.
#pragma once

#include "context.h"
#include "controls.h"
#include "leaves.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace hba::kit {

class Page;
class TopBar;

// A row of a group: how tall it is in the window's pixels, its frames, and where it puts them. `place` is given the
// row's bounds in its page (the macros' and sources': in the window), and nothing while its leaf is not the one
// showing.
struct NarrowRow {
    Span height;
    std::vector<visage::Frame*> frames;
    std::function<void(std::optional<visage::Bounds>)> place;
};
struct NarrowGroup {
    std::string name;
    std::vector<NarrowRow> rows;
};
// A page's picture, and the name of its leaf where it has one of its own.
struct NarrowPicture {
    std::string name;
    Span height;
};

// What a product's stage shows in a narrow window, all in the window's pixels: its stations' tabs, the picture of the
// page open where the stage draws it, and its modulation sources. The stage covers the window under the top bar.
class NarrowStage {
  public:
    virtual ~NarrowStage() = default;
    virtual float stationsHeight() const = 0;
    // Nothing where the page draws its own.
    virtual std::optional<NarrowPicture> narrowPicture(float width) const = 0;
    virtual float sourcesHeight(float width) = 0;
    // In the stage; nothing for what does not show.
    virtual void placeNarrow(visage::Bounds stations, std::optional<visage::Bounds> picture,
                             std::optional<visage::Bounds> sources) = 0;
};

// A deck that says which of its pages shows (DeckPages).
class NarrowDeck {
  public:
    virtual ~NarrowDeck() = default;
    virtual visage::Frame* shownPage() const = 0;
};

class NarrowLayout {
  public:
    struct Parts {
        TopBar& topBar;
        Panel& stage; // a NarrowStage
        Panel& deck;  // a NarrowDeck
        Panel& macroBar;
    };
    NarrowLayout(Context& context, Parts parts);
    ~NarrowLayout();
    NarrowLayout(const NarrowLayout&) = delete;
    NarrowLayout& operator=(const NarrowLayout&) = delete;

    // The leaves' tabs, which the window places over the rest.
    visage::Frame& tabs() { return tabs_; }

    // Lays the editor out in a window of this many logical pixels.
    void lay(float width, float height);
    // Back to the design: what only a narrow window shows, or puts away, is as it was.
    void leave();

  private:
    void turnTo(int leaf);
    std::vector<std::string> strays();
    Page* page() const;
    std::vector<NarrowGroup> groups(Page& page, float width);
    std::vector<std::string> labels(const std::vector<NarrowGroup>& groups, const LeafPlan& plan,
                                    const std::string& picture, float width) const;

    Context& context_;
    Parts parts_;
    NarrowStage& stage_;
    NarrowDeck& deck_;
    TabRow tabs_;
    std::vector<std::string> names_;
    // Where each leaf starts, a group's name and one of its rows, and where each page was last left.
    using Place = std::pair<std::string, std::size_t>;
    std::vector<Place> places_;
    std::map<const visage::Frame*, Place> left_;
    int shown_ = 0;
    std::optional<visage::Bounds> sources_; // where the row of sources stands, in the window
};

} // namespace hba::kit
