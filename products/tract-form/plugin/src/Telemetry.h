// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "tf/telemetry.h"

#include <hba/host/telemetry_channel.h>

namespace tf {

using TelemetryChannel = hba::host::TelemetryChannel<TelemetrySnapshot>;

} // namespace tf
