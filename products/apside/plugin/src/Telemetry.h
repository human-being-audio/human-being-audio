// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "aps/telemetry.h"

#include <hba/host/telemetry_channel.h>

namespace aps {

using TelemetryChannel = hba::host::TelemetryChannel<TelemetrySnapshot>;

} // namespace aps
