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

} // namespace hba::host
