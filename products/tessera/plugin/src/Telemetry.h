// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "ts/telemetry.h"

#include <hba/host/telemetry_channel.h>

namespace ts {

using TelemetryChannel = hba::host::TelemetryChannel<TelemetrySnapshot>;

} // namespace ts
