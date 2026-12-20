// SPDX-License-Identifier: GPL-3.0-or-later
#import <UIKit/UIKit.h>
#include <hba/host/visage_surface.h>

namespace hba::host {

VisageSurface::VisageSurface() { setView([[[UIView alloc] initWithFrame:CGRectZero] autorelease]); }

} // namespace hba::host
