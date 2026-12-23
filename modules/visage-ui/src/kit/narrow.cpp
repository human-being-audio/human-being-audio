// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/kit/narrow.h>

#include <hba/kit/page.h>
#include <hba/kit/top_bar.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace hba::kit {

namespace {
// In design pixels: the page's margins, what stands between a picture and what is under or beside it, a group's name
// over it, and the tabs' type.
constexpr float kMargin = 16.0f, kGap = 12.0f, kCaption = 18.0f, kTabSize = 11.5f, kTabGap = 18.0f;
// A window this wide and no taller than its rows need (a phone on its side) puts two things side by side: a page's own
// tabs and its leaves', and a picture and its controls, between which is room for the square of a finger on the first
// of the controls.
constexpr float kBroadFrom = 600.0f, kPictureShare = 0.43f, kBesideGap = 24.0f;
// The names every page's last two groups go by.
constexpr const char* kMacros = "Macros";
constexpr const char* kSources = "Sources";

constexpr float kFinger = hba::ui::TouchRouter::kSquare;
} // namespace

NarrowLayout::NarrowLayout(Context& context, Parts parts)
    : context_(context), parts_(parts), stage_(dynamic_cast<NarrowStage&>(parts.stage)),
      deck_(dynamic_cast<NarrowDeck&>(parts.deck)),
      tabs_(context, {}, [this] { return shown_; }, [this](int leaf) { turnTo(leaf); }, kTabSize, kTabGap) {
    tabs_.setName("Page part");
    tabs_.setVisible(false);
    context_.leaves.names = [this] { return names_; };
    context_.leaves.shown = [this] { return shown_; };
    context_.leaves.show = [this](int leaf) { turnTo(leaf); };
    context_.leaves.strays = [this] { return strays(); };
}

NarrowLayout::~NarrowLayout() { context_.leaves = {}; }

Page* NarrowLayout::page() const { return dynamic_cast<Page*>(deck_.shownPage()); }

std::vector<std::string> NarrowLayout::strays() {
    std::vector<std::string> told;
    if (const Page* open = page())
        for (const std::string& name : open->strays())
            told.push_back("'" + name + "' is on none of the page's leaves (Page::group, picture or wideOnly)");
    if (tabs_.isVisible() && tabs_.preferredHeight(tabs_.width()) > tabs_.height() + 0.5f)
        told.push_back("the leaves' tabs need a second row, which nothing shows (fewer or shorter group names)");
    return told;
}

void NarrowLayout::turnTo(int leaf) {
    if (leaf < 0 || leaf >= static_cast<int>(places_.size()) || leaf == shown_)
        return;
    left_[deck_.shownPage()] = places_[static_cast<std::size_t>(leaf)];
    if (context_.relayout)
        context_.relayout();
}

std::vector<NarrowGroup> NarrowLayout::groups(Page& page, float width) {
    auto groups = page.narrowGroups(width);
    std::erase_if(groups, [](const NarrowGroup& group) { return group.rows.empty(); });
    // The macro bar has margins of its own.
    const float margin = context_.px(kMargin);
    const Span macros = parts_.macroBar.narrowHeight((width + 2.0f * margin) / context_.scale);
    groups.push_back({kMacros,
                      {{{context_.px(macros.least), context_.px(macros.most)},
                        {&parts_.macroBar},
                        [this, margin](std::optional<visage::Bounds> at) {
                            if (at)
                                parts_.macroBar.setBounds(at->x() - margin, at->y(), at->width() + 2.0f * margin,
                                                          at->height());
                        }}}});
    const float sources = stage_.sourcesHeight(width);
    if (sources > 0.0f)
        groups.push_back(
            {kSources, {{{sources, sources}, {}, [this](std::optional<visage::Bounds> at) { sources_ = at; }}}});
    return groups;
}

// Each leaf's tab: the names of its groups, or of its first alone where the row has no room for them all.
std::vector<std::string> NarrowLayout::labels(const std::vector<NarrowGroup>& groups, const LeafPlan& plan,
                                              const std::string& picture, float width) const {
    std::vector<std::string> whole, brief;
    for (const Leaf& leaf : plan.leaves) {
        std::string joined;
        for (const LeafPart& part : leaf.parts) {
            std::string name = groups[part.group].name;
            std::size_t cut = 1; // a group cut across leaves is numbered from its second
            for (const Leaf& before : plan.leaves) {
                if (&before == &leaf)
                    break;
                for (const LeafPart& earlier : before.parts)
                    cut += earlier.group == part.group ? 1 : 0;
            }
            if (cut > 1)
                name += " " + std::to_string(cut);
            if (joined.empty())
                brief.push_back(name);
            joined += (joined.empty() ? "" : ", ") + name;
        }
        if (leaf.parts.empty()) {
            joined = picture;
            brief.push_back(picture);
        }
        whole.push_back(std::move(joined));
    }
    TokenStrip row;
    row.setStyle(kTabSize, kTabGap, 24.0f);
    row.setItems(whole);
    row.layout(context_, width);
    return row.contentHeight(context_) <= context_.px(kTabSize + 10.0f) + 0.5f ? whole : brief;
}

void NarrowLayout::lay(float width, float height) {
    const auto px = [this](float v) { return context_.px(v); };
    const float bar = std::round(parts_.topBar.narrowHeight());
    parts_.topBar.setBounds(0.0f, 0.0f, width, bar);
    parts_.stage.setBounds(0.0f, bar, width, std::max(0.0f, height - bar));
    parts_.stage.setVisible(true);
    const float stations = std::round(stage_.stationsHeight());
    const visage::Bounds stationsAt{0.0f, 0.0f, width, stations};
    const float top = bar + stations;
    const std::string& asked = context_.turnTo;

    Page* open = page();
    if (open == nullptr || open->covered()) {
        // The library, or a browser opened over its page: the whole of what is under the stations, laid out for it.
        names_.assign(1, {});
        places_.assign(1, {});
        shown_ = 0;
        tabs_.setVisible(false);
        parts_.macroBar.setVisible(false);
        parts_.deck.setVisible(true);
        parts_.deck.setBounds(0.0f, top, width, std::max(0.0f, height - top));
        if (open != nullptr)
            open->placeNarrow({});
        stage_.placeNarrow(stationsAt, {}, {});
        return;
    }

    const float margin = px(kMargin), gap = px(kGap), inner = std::max(1.0f, width - 2.0f * margin);
    const float room = std::max(0.0f, height - top - px(4.0f));
    const float ownTabs = open->narrowTabsHeight();

    auto picture = stage_.narrowPicture(inner);
    const bool staged = picture.has_value();
    if (!staged)
        picture = open->narrowPicture(inner);
    if (picture) { // a good part of the window, however little it can do with
        const float share = std::min(0.35f * inner, 0.3f * room);
        picture->height.least = std::min(std::max(picture->height.least, share), picture->height.most);
    }

    // Where the page's own tabs and the leaves' share a row, it is taken whatever the plan.
    const bool broad = inner >= px(kBroadFrom), oneRow = broad && ownTabs > 0.0f;
    const float body = room - (oneRow ? kFinger : ownTabs);
    const auto planned = [&](const std::vector<NarrowGroup>& groups, Span over) {
        std::vector<LeafGroup> heights;
        for (const auto& group : groups) {
            LeafGroup& leaf = heights.emplace_back(LeafGroup{group.name, {}});
            for (const auto& row : group.rows)
                leaf.rows.push_back(row.height);
        }
        // The room a picture keeps from what is under it.
        if (over.most > 0.0f)
            over = {over.least + gap, over.most + gap};
        return planLeaves({body, oneRow ? 0.0f : kFinger, px(kCaption), over}, heights);
    };
    float left = margin, across = inner;
    auto rows = groups(*open, inner);
    LeafPlan plan = planned(rows, picture ? picture->height : Span{});
    std::optional<visage::Bounds> pictureAt;

    bool beside = false;
    const float half = std::round(kPictureShare * inner), leavesX = margin + half + px(kBesideGap);
    if (picture && plan.pictureTurns() && broad) {
        const auto there = staged ? stage_.narrowPicture(half) : open->narrowPicture(half);
        beside = there && there->height.least <= body - (oneRow ? 0.0f : kFinger);
    }
    if (beside) {
        left = leavesX;
        across = margin + inner - left;
        rows = groups(*open, across);
        plan = planned(rows, {});
    }

    // The page's own tabs, its picture and the leaves' tabs, all of which stay where they are from leaf to leaf.
    float y = top;
    std::optional<visage::Bounds> ownTabsAt;
    if (ownTabs > 0.0f)
        ownTabsAt = visage::Bounds{margin, y, oneRow ? half : inner, ownTabs};
    if (!oneRow)
        y += ownTabs;
    if (plan.picture > 0.0f) {
        pictureAt = visage::Bounds{margin, y, inner, plan.picture - gap};
        y += plan.picture;
    }
    const float tabsX = oneRow ? leavesX : margin, tabsW = margin + inner - tabsX;

    if (auto names = labels(rows, plan, picture ? picture->name : std::string(), tabsW); names != names_) {
        names_ = std::move(names);
        tabs_.setItems(names_);
    }
    places_.clear();
    for (const Leaf& leaf : plan.leaves)
        places_.push_back(leaf.parts.empty() ? Place{}
                                             : Place{rows[leaf.parts.front().group].name, leaf.parts.front().first});
    Place& at = left_[deck_.shownPage()];
    if (!asked.empty() &&
        std::any_of(rows.begin(), rows.end(), [&asked](const NarrowGroup& group) { return group.name == asked; }))
        at = {asked, 0};
    shown_ = 0;
    for (std::size_t i = 0; i < plan.leaves.size(); ++i)
        for (const LeafPart& part : plan.leaves[i].parts)
            if (rows[part.group].name == at.first && part.first <= at.second && at.second < part.first + part.count)
                shown_ = static_cast<int>(i);
    const Leaf leaf = plan.leaves.empty() ? Leaf{} : plan.leaves[static_cast<std::size_t>(shown_)];

    tabs_.setVisible(plan.tabs());
    if (plan.tabs()) {
        const float line = px(kTabSize + 10.0f);
        tabs_.setBounds(tabsX, y + 0.5f * (kFinger - line), tabsW, line);
    }
    if (plan.tabs() || oneRow)
        y += kFinger;
    if (beside)
        pictureAt = visage::Bounds{margin, y, half, height - px(4.0f) - y};
    else if (plan.pictureTurns() && shown_ == 0)
        pictureAt = visage::Bounds{margin, y, inner, plan.body - gap};

    // The page reaches from the first thing of its own to the last, so that nothing of the stage's is under it.
    std::vector<std::pair<const NarrowRow*, visage::Bounds>> placed;
    std::vector<std::pair<std::string, visage::Point>> captions;
    std::vector<Span> spans;
    const bool named = leaf.parts.size() > 1;
    for (const LeafPart& part : leaf.parts)
        for (std::size_t i = part.first; i < part.first + part.count; ++i)
            spans.push_back(rows[part.group].rows[i].height);
    const float captioned = named ? px(kCaption) * static_cast<float>(leaf.parts.size()) : 0.0f;
    const auto heights = shareHeight(spans, plan.body - captioned);
    const std::size_t shared = rows.size() - (rows.back().name == kSources ? 2 : 1);
    float pageLeft = width, pageRight = 0.0f, pageTop = height, pageEnd = 0.0f;
    const float side = beside ? 0.5f * px(kBesideGap) : margin;
    const auto reaches = [&](const visage::Bounds& bounds) {
        pageLeft = std::min(pageLeft, std::max(0.0f, bounds.x() - side));
        pageRight = std::max(pageRight, std::min(width, bounds.right() + side));
        pageTop = std::min(pageTop, bounds.y());
        pageEnd = std::max(pageEnd, bounds.bottom());
    };
    if (ownTabsAt)
        reaches(*ownTabsAt);
    if (pictureAt && !staged)
        reaches(*pictureAt);
    std::size_t next = 0;
    for (const LeafPart& part : leaf.parts) {
        if (named) {
            if (part.group < shared || !beside) { // beside a picture the page would reach over the sources
                captions.push_back({rows[part.group].name, {left, y + px(3.0f)}});
                reaches({left, y, across, px(kCaption)});
            }
            y += px(kCaption);
        }
        for (std::size_t i = part.first; i < part.first + part.count; ++i) {
            const visage::Bounds bounds{left, y, across, heights[next]};
            y += heights[next++];
            placed.push_back({&rows[part.group].rows[i], bounds});
            if (part.group < shared)
                reaches(bounds);
        }
    }

    const bool own = pageEnd > pageTop;
    parts_.deck.setVisible(own);
    if (own)
        parts_.deck.setBounds(pageLeft, pageTop, pageRight - pageLeft, pageEnd - pageTop);
    const auto inPage = [pageLeft, pageTop](const visage::Bounds& bounds) {
        return visage::Bounds{bounds.x() - pageLeft, bounds.y() - pageTop, bounds.width(), bounds.height()};
    };
    Page::NarrowPlace place;
    if (ownTabsAt)
        place.tabs = inPage(*ownTabsAt);
    if (pictureAt && !staged)
        place.picture = inPage(*pictureAt);
    for (auto& [name, point] : captions)
        place.captions.push_back({name, {point.x - pageLeft, point.y - pageTop}});

    sources_.reset();
    bool macros = false;
    for (std::size_t g = 0; g < rows.size(); ++g)
        for (const NarrowRow& row : rows[g].rows) {
            const auto it =
                std::find_if(placed.begin(), placed.end(), [&row](const auto& entry) { return entry.first == &row; });
            if (it == placed.end()) {
                row.place(std::nullopt);
                continue;
            }
            row.place(g < shared ? inPage(it->second) : it->second);
            if (g < shared)
                place.shown.insert(place.shown.end(), row.frames.begin(), row.frames.end());
            macros = macros || rows[g].name == kMacros;
        }
    open->placeNarrow(std::move(place));
    parts_.macroBar.setVisible(macros);
    const auto inStage = [bar](const visage::Bounds& bounds) {
        return visage::Bounds{bounds.x(), bounds.y() - bar, bounds.width(), bounds.height()};
    };
    std::optional<visage::Bounds> stagePicture, stageSources;
    if (pictureAt && staged && (beside || plan.picture > 0.0f || shown_ == 0))
        stagePicture = inStage(*pictureAt);
    if (sources_)
        stageSources = inStage(*sources_);
    stage_.placeNarrow(stationsAt, stagePicture, stageSources);
}

void NarrowLayout::leave() {
    tabs_.setVisible(false);
    parts_.deck.setVisible(true);
    parts_.macroBar.setVisible(true);
    names_.clear();
    places_.clear();
    shown_ = 0;
}

} // namespace hba::kit
