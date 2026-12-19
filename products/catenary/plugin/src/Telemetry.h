// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "ct/telemetry.h"

#include <hba/host/telemetry_channel.h>

namespace ct {

using TelemetryChannel = hba::host::TelemetryChannel<TelemetrySnapshot>;

} // namespace ct
