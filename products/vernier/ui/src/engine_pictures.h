// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "theme.h"
#include <hba/kit/page.h>
#include <hba/kit/sample_engine.h>

namespace vn::ui::pictures {
namespace kit = hba::kit::engines;

kit::GranularSetup granular(Context&);
kit::AdditiveSetup additive(Context&);
kit::SpectralSetup spectral(Context&);
void populate(hba::kit::PageOf<Context>&, Context&, visage::Frame& classic);

} // namespace vn::ui::pictures
