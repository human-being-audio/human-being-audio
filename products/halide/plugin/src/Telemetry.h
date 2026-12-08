// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "hl/telemetry.h"

#include <hba/host/telemetry_channel.h>

namespace hl {

using TelemetryChannel = hba::host::TelemetryChannel<TelemetrySnapshot>;

} // namespace hl
