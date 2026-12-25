// SPDX-License-Identifier: GPL-3.0-or-later
// A page in a narrow window: its groups as rows a finger apart, and what of it shows on the leaf open.
#include <hba/kit/page.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace hba::kit {

namespace {

// What is added before the page names a group.
constexpr const char* kUnnamedGroup = "Controls";
// Between frames that stand side by side, in design pixels.
constexpr float kGap = 12.0f;
// A frame at least this tall in the deck is a picture, which can use more room or do with less; the rest are rows of
// words. In design pixels.
constexpr float kPictureFrom = 60.0f;

// A row a finger presses: its middle a finger's square from the next one's.
constexpr float kFingerRow = hba::ui::TouchRouter::kSquare + 1.0f;
// Rows spread a little into a leaf that has the room.
Span roomy(float least) { return {least, 1.3f * least}; }

// How many cells at least `least` across fit in `width`, and of those the fewest that keep `count` on as few rows: four
// where three fit make two rows of two.
std::size_t columnsFor(std::size_t count, float width, float least, float gap) {
    const auto fit = std::max<std::size_t>(1, static_cast<std::size_t>((width + gap) / (least + gap) + 0.001f));
    const std::size_t rows = (count + fit - 1) / fit;
    return (count + rows - 1) / rows;
}

visage::Bounds cellOf(const visage::Bounds& row, std::size_t column, std::size_t columns, float gap) {
    const float w = (row.width() - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns);
    return {row.x() + static_cast<float>(column) * (w + gap), row.y(), w, row.height()};
}

} // namespace

void Page::group(const std::string& name) {
    const auto it = std::find(groups_.begin(), groups_.end(), name);
    group_ = static_cast<int>(it - groups_.begin());
    if (it == groups_.end())
        groups_.push_back(name);
}

void Page::picture(visage::Frame& frame, std::string name) {
    std::erase_if(blocks_, [&frame](const Block& block) { return block.frame == &frame; });
    picture_ = &frame;
    pictureName_ = std::move(name);
}

void Page::wideOnly(visage::Frame& frame) {
    std::erase_if(blocks_, [&frame](const Block& block) { return block.frame == &frame; });
    if (picture_ == &frame)
        picture_ = nullptr;
    wideOnly_.push_back(&frame);
}

void Page::narrowOnly(std::function<std::unique_ptr<visage::Frame>()> make, Span height) {
    late_.push_back({std::move(make), height, group_});
}

void Page::drawn(visage::Frame& frame, std::vector<DrawnRow> rows, std::string picture) {
    std::erase_if(blocks_, [&frame](const Block& block) { return block.frame == &frame; });
    for (std::size_t i = picture.empty() ? 0 : 1; i < rows.size(); ++i)
        group(rows[i].group);
    drawn_ = {&frame, std::move(rows), std::move(picture)};
}

void Page::setShown(visage::Frame& frame, bool shown) {
    if (shown)
        off_.erase(&frame);
    else
        off_.insert(&frame);
    applyShown(frame);
}

void Page::applyShown(visage::Frame& frame) {
    // Only on a change: Visage redraws a frame each time it is made visible, already visible or not.
    const bool shown = !off_.contains(&frame) && !turned_.contains(&frame);
    if (frame.isVisible() != shown)
        frame.setVisible(shown);
}

std::vector<visage::Frame*> Page::managed() const {
    std::vector<visage::Frame*> frames(wideOnly_);
    for (visage::Frame* frame : {static_cast<visage::Frame*>(tabs_), picture_, drawn_.frame})
        if (frame != nullptr)
            frames.push_back(frame);
    for (const auto& block : blocks_)
        frames.push_back(block.frame);
    for (const auto& value : values_)
        frames.push_back(value.tape);
    for (const auto& item : left_)
        frames.push_back(item.frame);
    for (const auto& [tape, group] : tapeGroups_)
        frames.push_back(tape);
    for (const auto& row : narrowRows_)
        frames.insert(frames.end(), row.frames.begin(), row.frames.end());
    for (const auto& late : late_)
        if (late.frame != nullptr)
            frames.push_back(late.frame);
    return frames;
}

std::vector<std::string> Page::strays() const {
    auto held = managed();
    held.insert(held.end(), covers_.begin(), covers_.end());
    std::vector<std::string> names;
    for (const visage::Frame* child : children())
        if (std::find(held.begin(), held.end(), child) == held.end())
            names.push_back(child->name());
    return names;
}

bool Page::covered() const {
    return std::any_of(covers_.begin(), covers_.end(), [](const visage::Frame* frame) { return frame->isVisible(); });
}

float Page::narrowTabsHeight() const { return tabs_ != nullptr ? hba::ui::TouchRouter::kSquare : 0.0f; }

std::optional<NarrowPicture> Page::narrowPicture(float width) const {
    if (!drawn_.picture.empty())
        return NarrowPicture{drawn_.picture, drawn_.rows.front().height(width)};
    if (picture_ == nullptr)
        return std::nullopt;
    if (const auto* panel = dynamic_cast<const Panel*>(picture_)) {
        const Span own = panel->narrowHeight(width / context_.scale);
        if (own.most > 0.0f)
            return NarrowPicture{pictureName_, {px(own.least), px(own.most)}};
    }
    return NarrowPicture{pictureName_, {px(104.0f), 0.6f * width}};
}

std::vector<NarrowGroup> Page::narrowGroups(float width) {
    const auto unnamed = [this] {
        const auto none = [](const auto& entry) { return entry.group < 0; };
        return std::any_of(blocks_.begin(), blocks_.end(), none) || std::any_of(values_.begin(), values_.end(), none) ||
               std::any_of(left_.begin(), left_.end(), none) ||
               std::any_of(narrowRows_.begin(), narrowRows_.end(), none) ||
               std::any_of(late_.begin(), late_.end(), none) ||
               std::any_of(tapeGroups_.begin(), tapeGroups_.end(), [](const auto& tape) { return tape.second < 0; });
    };
    std::vector<NarrowGroup> groups;
    if (unnamed())
        groups.push_back({kUnnamedGroup, {}});
    const int first = -static_cast<int>(groups.size());
    for (const auto& name : groups_)
        groups.push_back({name, {}});
    for (std::size_t i = 0; i < groups.size(); ++i) {
        const int index = first + static_cast<int>(i);
        NarrowGroup& group = groups[i];
        for (std::size_t r = drawn_.picture.empty() ? 0 : 1; r < drawn_.rows.size(); ++r)
            if (drawn_.rows[r].group == group.name)
                group.rows.push_back({drawn_.rows[r].height(width), {}, drawn_.rows[r].place});
        for (auto& late : late_)
            if (late.group == index) {
                if (late.frame == nullptr)
                    late.frame = adopt(late.make());
                visage::Frame* frame = late.frame;
                group.rows.push_back({{px(late.height.least), px(late.height.most)},
                                      {frame},
                                      [frame, gap = px(6.0f)](std::optional<visage::Bounds> at) {
                                          if (at)
                                              frame->setBounds(at->x(), at->y(), at->width(), at->height() - gap);
                                      }});
            }
        addBlockRows(group, index, width);
        addValueRows(group, index, width);
        addChoiceRows(group, index, width);
    }
    return groups;
}

// What is placed, a row for each top it has in the deck, side by side as there.
void Page::addBlockRows(NarrowGroup& group, int index, float width) {
    std::vector<Block> blocks;
    std::copy_if(blocks_.begin(), blocks_.end(), std::back_inserter(blocks),
                 [index](const Block& block) { return block.group == index; });
    std::stable_sort(blocks.begin(), blocks.end(),
                     [](const Block& a, const Block& b) { return a.y != b.y ? a.y < b.y : a.x < b.x; });
    for (std::size_t from = 0; from < blocks.size();) {
        std::vector<Block> row;
        while (from + row.size() < blocks.size() && blocks[from + row.size()].y == blocks[from].y)
            row.push_back(blocks[from + row.size()]);
        from += row.size();
        float tall = 0.0f, over = 0.0f, across = 0.0f;
        std::size_t places = 0;
        NarrowRow out;
        for (std::size_t i = 0; i < row.size(); ++i) {
            const Block& block = row[i];
            tall = std::max(tall, block.h);
            over = std::max(over, block.over);
            if (i == 0 || block.x != row[i - 1].x) {
                across += block.w;
                ++places;
            }
            out.frames.push_back(block.frame);
        }
        const auto* panel = row.size() == 1 ? dynamic_cast<const Panel*>(row.front().frame) : nullptr;
        const Span own = panel != nullptr ? panel->narrowHeight(width / context_.scale) : Span{};
        const bool fills = own.most > 0.0f || tall >= kPictureFrom;
        const float around = px(over) + 0.5f * px(kGap); // its caption, and what stands under it
        if (own.most > 0.0f)
            out.height = {around + px(own.least), around + px(own.most)};
        else if (fills)
            out.height = {around + std::min(px(tall), px(96.0f)), around + std::max(px(tall), 0.55f * width)};
        else
            out.height = roomy(std::max(kFingerRow, px(over) + 0.5f * (px(tall) + kFingerRow)));
        out.place = [row, places, fills, across, over = px(over), gap = px(kGap),
                     scale = context_.scale](std::optional<visage::Bounds> at) {
            if (!at)
                return;
            const float room = at->width() - gap * static_cast<float>(places - 1);
            float x = at->x(), next = x;
            for (std::size_t i = 0; i < row.size(); ++i) {
                const Block& block = row[i];
                const float w = room * block.w / std::max(1.0f, across), h = scale * block.h;
                if (i == 0 || block.x != row[i - 1].x) {
                    x = next;
                    next += w + gap;
                }
                if (fills)
                    block.frame->setBounds(x, at->y() + over, w, std::max(0.0f, at->height() - over - 0.5f * gap));
                else // its words in the middle of a finger's row, under its caption
                    block.frame->setBounds(x, at->y() + std::max(over, at->height() - 0.5f * (kFingerRow + h)), w, h);
            }
        };
        group.rows.push_back(std::move(out));
    }
}

// The values in the order the deck reads them, those that share a place there sharing one here.
void Page::addValueRows(NarrowGroup& group, int index, float width) {
    std::vector<Value> values;
    std::copy_if(values_.begin(), values_.end(), std::back_inserter(values),
                 [index](const Value& value) { return value.group == index; });
    std::stable_sort(values.begin(), values.end(),
                     [](const Value& a, const Value& b) { return a.y != b.y ? a.y < b.y : a.x < b.x; });
    std::vector<std::vector<visage::Frame*>> cells;
    float least = 0.0f;
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i == 0 || values[i].x != values[i - 1].x || values[i].y != values[i - 1].y)
            cells.emplace_back();
        cells.back().push_back(values[i].tape);
        least = std::max(least, std::min(values[i].w, kNarrowValueW));
    }
    for (const auto& item : left_)
        if (item.value && item.group == index) {
            cells.push_back({item.frame});
            least = kNarrowValueW;
        }
    if (!cells.empty()) {
        const float gap = px(kGap), tall = px(46.0f);
        const std::size_t columns = columnsFor(cells.size(), width, px(least), gap);
        for (std::size_t from = 0; from < cells.size(); from += columns) {
            const std::vector<std::vector<visage::Frame*>> row(
                cells.begin() + static_cast<std::ptrdiff_t>(from),
                cells.begin() + static_cast<std::ptrdiff_t>(std::min(cells.size(), from + columns)));
            NarrowRow out;
            out.height = roomy(std::max(px(54.0f), kFingerRow));
            for (const auto& cell : row)
                out.frames.insert(out.frames.end(), cell.begin(), cell.end());
            out.place = [row, columns, gap, tall](std::optional<visage::Bounds> at) {
                if (at)
                    for (std::size_t i = 0; i < row.size(); ++i) {
                        const auto cell = cellOf(*at, i, columns, gap);
                        for (visage::Frame* frame : row[i])
                            frame->setBounds(cell.x(), cell.y() + 0.5f * (cell.height() - tall), cell.width(), tall);
                    }
            };
            group.rows.push_back(std::move(out));
        }
    }
    for (const auto& [tape, tapeGroup] : tapeGroups_)
        if (tapeGroup == index)
            group.rows.push_back({roomy(std::max(px(54.0f), kFingerRow)),
                                  {tape},
                                  [tape, tall = px(46.0f)](std::optional<visage::Bounds> at) {
                                      if (at)
                                          tape->setBounds(at->x(), at->y() + 0.5f * (at->height() - tall), at->width(),
                                                          tall);
                                  }});
}

void Page::addChoiceRows(NarrowGroup& group, int index, float width) {
    const float gap = px(kGap);
    std::vector<const LeftItem*> items;
    for (const auto& item : left_)
        if (item.group == index && !item.value &&
            std::find(wideOnly_.begin(), wideOnly_.end(), item.frame) == wideOnly_.end())
            items.push_back(&item);
    for (std::size_t from = 0; from < items.size();) {
        const LeftItem& first = *items[from];
        // What can share a row is gathered into its first one's, whatever stands between them in the deck.
        const auto kinEnd = std::stable_partition(
            items.begin() + static_cast<std::ptrdiff_t>(from) + 1, items.end(),
            [&first](const LeftItem* item) { return first.shares > 0.0f && item->shares == first.shares; });
        const auto kin = static_cast<std::size_t>(kinEnd - items.begin()) - from;
        const std::size_t columns = first.shares > 0.0f ? columnsFor(kin, width, px(first.shares), gap) : 1;
        std::vector<visage::Frame*> row;
        for (std::size_t i = 0; i < std::min(kin, columns); ++i)
            row.push_back(items[from + i]->frame);
        from += row.size();

        const float tall = first.row         ? first.row->preferredHeight(width)
                           : first.preferred ? first.preferred(width)
                                             : px(first.height);
        // Words wrapped onto rows are pressed from the first row's middle to the last one's.
        const float line = first.line > 0.0f ? std::min(tall, px(first.line)) : tall;
        const float under = std::max(px(4.0f), 0.5f * (kFingerRow - line));
        const float above = std::max(first.caption.empty() ? 0.0f : px(16.0f), under);
        group.rows.push_back({roomy(above + tall + under), row,
                              [row, columns, gap, tall, above, under](std::optional<visage::Bounds> at) {
                                  if (!at)
                                      return;
                                  const float spare = 0.5f * (at->height() - above - tall - under);
                                  for (std::size_t i = 0; i < row.size(); ++i) {
                                      const auto cell = cellOf(*at, i, columns, gap);
                                      row[i]->setBounds(cell.x(), cell.y() + spare + above, cell.width(), tall);
                                  }
                              }});
    }
    for (const auto& own : narrowRows_)
        if (own.group == index)
            group.rows.push_back({roomy(std::max(px(own.height), kFingerRow)), own.frames,
                                  [frames = own.frames, gap, tall = px(own.height)](std::optional<visage::Bounds> at) {
                                      if (at)
                                          for (std::size_t i = 0; i < frames.size(); ++i) {
                                              const auto cell = cellOf(*at, i, frames.size(), gap);
                                              frames[i]->setBounds(cell.x(), cell.y() + 0.5f * (cell.height() - tall),
                                                                   cell.width(), tall);
                                          }
                                  }});
}

void Page::placeNarrow(NarrowPlace place) {
    narrowed_ = true;
    if (narrowTabs_)
        off_.erase(tabs_);
    if (tabs_ != nullptr && place.tabs) {
        // Its words in the middle of the row.
        tabs_->setBounds(place.tabs->x(), place.tabs->y() + 0.5f * (place.tabs->height() - px(20.0f)),
                         place.tabs->width(), px(20.0f));
        place.shown.push_back(tabs_);
    }
    if (!drawn_.picture.empty())
        drawn_.rows.front().place(place.picture);
    else if (picture_ != nullptr && place.picture) {
        picture_->setBounds(place.picture->x(), place.picture->y(), place.picture->width(), place.picture->height());
        place.shown.push_back(picture_);
    }
    for (visage::Frame* frame : covers_)
        frame->setBounds(0.0f, 0.0f, width(), height());
    if (drawn_.frame != nullptr && !covered()) {
        drawn_.frame->setBounds(0.0f, 0.0f, width(), height());
        place.shown.push_back(drawn_.frame);
    }
    for (visage::Frame* frame : managed()) {
        if (std::find(place.shown.begin(), place.shown.end(), frame) != place.shown.end())
            turned_.erase(frame);
        else
            turned_.insert(frame);
        applyShown(*frame);
    }
    captions_ = std::move(place.captions);
    redraw();
}

void Page::leaveNarrow() {
    if (!std::exchange(narrowed_, false))
        return;
    turned_.clear();
    captions_.clear();
    if (narrowTabs_)
        off_.insert(tabs_);
    for (visage::Frame* frame : managed())
        applyShown(*frame);
    for (const auto& late : late_)
        if (late.frame != nullptr)
            late.frame->setVisible(false);
}

void Page::drawNarrow(visage::Canvas& canvas) {
    for (const auto& [name, at] : captions_)
        caps(canvas, context_, name, at.x, at.y, px(12.0f), 0.62f, 8.5f);
    for (const auto& item : left_)
        if (!item.caption.empty() && item.frame->isVisible())
            caps(canvas, context_, item.caption, item.frame->x(), item.frame->y() - px(15.0f), px(12.0f), 0.42f, 8.5f);
    if (onDraw)
        onDraw(canvas);
}

} // namespace hba::kit
