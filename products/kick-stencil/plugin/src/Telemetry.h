// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "dt/engine.h"

#include <hba/host/telemetry_channel.h>

namespace dt {

using TelemetryChannel = hba::host::TelemetryChannel<TelemetrySnapshot>;

} // namespace dt
