// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "hl/telemetry.h"

#include <hba/host/telemetry_channel.h>

namespace hl {

using TelemetryChannel = hba::host::TelemetryChannel<TelemetrySnapshot>;

} // namespace hl
