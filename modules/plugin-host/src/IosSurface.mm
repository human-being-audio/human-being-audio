// SPDX-License-Identifier: GPL-3.0-or-later
#import <UIKit/UIKit.h>
#include <hba/host/visage_surface.h>

#include <algorithm>

// The surface's view, which tells the editor each time UIKit lays it out: a window resized, its controls shown.
@interface HbaSurfaceView : UIView
@property(nonatomic) hba::host::VisageSurface* surface;
@end

@implementation HbaSurfaceView
- (void)layoutSubviews {
    [super layoutSubviews];
    if (self.surface != nullptr && self.surface->onLayout)
        self.surface->onLayout();
}
- (void)safeAreaInsetsDidChange {
    [super safeAreaInsetsDidChange];
    [self setNeedsLayout];
}
@end

@interface HbaScreenRegionsView : UIView
@property(nonatomic) hba::host::ScreenRegions* regions;
@end

@implementation HbaScreenRegionsView
- (void)layoutSubviews {
    [super layoutSubviews];
    if (self.regions != nullptr)
        self.regions->read();
}
- (void)safeAreaInsetsDidChange {
    [super safeAreaInsetsDidChange];
    [self setNeedsLayout];
}
@end

namespace hba::host {

VisageSurface::VisageSurface() {
    auto* view = [[[HbaSurfaceView alloc] initWithFrame:CGRectZero] autorelease];
    view.surface = this;
    setView(view);
}

float VisageSurface::cornerInset() const {
    auto* view = static_cast<UIView*>(getView());
    if (view == nil || view.window == nil)
        return 0.0f;
    if (@available(iOS 26.0, *)) {
        // The safe area adapted to the window's corner controls, less the safe area itself: the controls' reach.
        auto* region =
            [UIViewLayoutRegion safeAreaLayoutRegionWithCornerAdaptation:UIViewLayoutRegionAdaptivityAxisHorizontal];
        const UIEdgeInsets adapted = [view edgeInsetsForLayoutRegion:region];
        return static_cast<float>(std::max<CGFloat>(0.0, adapted.left - view.safeAreaInsets.left));
    }
    return 0.0f;
}

ScreenRegions::ScreenRegions() {
    setInterceptsMouseClicks(false, false);
    auto* view = [[[HbaScreenRegionsView alloc] initWithFrame:CGRectZero] autorelease];
    view.userInteractionEnabled = NO;
    view.backgroundColor = UIColor.clearColor;
    view.regions = this;
    setView(view);
}

ScreenRegions::~ScreenRegions() { static_cast<HbaScreenRegionsView*>(getView()).regions = nullptr; }

juce::Rectangle<int> ScreenRegions::clearArea() const { return covered_.subtractedFrom(getLocalBounds()); }

juce::Rectangle<int> ScreenRegions::widened(juce::Rectangle<int> area) const {
    const auto clear = clearArea();
    const auto to = [&](juce::Rectangle<int> wider, juce::Rectangle<int> side) {
        const auto touches = [](juce::Rectangle<int> r) {
            return [r](const juce::Rectangle<int>& corner) { return corner.intersects(r); };
        };
        const bool forCorner = std::any_of(corners_.begin(), corners_.end(), touches(side));
        return forCorner && std::none_of(corners_.begin(), corners_.end(), touches(wider)) ? wider : area;
    };
    if (area.getX() == clear.getX())
        area = to(area.withLeft(0), getLocalBounds().withRight(clear.getX()));
    if (area.getRight() == clear.getRight())
        area = to(area.withRight(getWidth()), getLocalBounds().withLeft(clear.getRight()));
    return area;
}

void ScreenRegions::read() {
    auto* view = static_cast<UIView*>(getView());
    const UIEdgeInsets insets = view.safeAreaInsets;
    const juce::BorderSize<int> covered{juce::roundToInt(insets.top), juce::roundToInt(insets.left),
                                        juce::roundToInt(insets.bottom), juce::roundToInt(insets.right)};
    juce::Rectangle<int> fold;
    std::vector<juce::Rectangle<int>> corners;
    // Asked for in layoutSubviews, the regions have UIKit lay the view out again when they change.
    if (@available(iOS 27.1, *)) {
        const auto active = [view](UIViewReservedRegionKind* kind) {
            std::vector<juce::Rectangle<int>> found;
            for (UIViewReservedRegion* region in [view reservedRegionsOfKind:kind])
                if (region.active)
                    found.push_back(juce::Rectangle<double>(region.frame.origin.x, region.frame.origin.y,
                                                            region.frame.size.width, region.frame.size.height)
                                        .getSmallestIntegerContainer());
            return found;
        };
        for (const auto& bend : active(UIViewReservedRegionKind.divisionRegionKind))
            fold = bend;
        corners = active(UIViewReservedRegionKind.occlusionRegionKind);
    }
    if (covered == covered_ && fold == fold_ && corners == corners_)
        return;
    covered_ = covered;
    fold_ = fold;
    corners_ = std::move(corners);
    if (onChange)
        onChange();
}

} // namespace hba::host
