// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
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
