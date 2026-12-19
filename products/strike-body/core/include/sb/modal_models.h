// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Strike Body's 24-mode shell plays the studio's modal bodies (hba/dsp/modal.h), one per ShellModel.
#pragma once

#include "sb/params.h"

#include <hba/dsp/modal.h>
#include <hba/dsp/nonblocking.h>

namespace sb {

static_assert(kModeCount == hba::dsp::kModalModes);
static_assert(static_cast<int>(ShellModel::glassBell) + 1 == hba::dsp::kModalBodyCount &&
              static_cast<int>(ShellModel::hollowPipe) == static_cast<int>(hba::dsp::ModalBody::pipe));

using hba::dsp::ModalGeometry;
using hba::dsp::stretchedRatio;
using hba::dsp::strikeModeWeight;

inline const ModalGeometry& modalGeometry(ShellModel model) noexcept HBA_NONBLOCKING {
    return hba::dsp::modalGeometry(static_cast<hba::dsp::ModalBody>(model));
}

} // namespace sb
