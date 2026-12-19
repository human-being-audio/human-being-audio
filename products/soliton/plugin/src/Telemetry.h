// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "so/telemetry.h"

#include <hba/host/telemetry_channel.h>

namespace so {

using TelemetryChannel = hba::host::TelemetryChannel<TelemetrySnapshot>;

} // namespace so
