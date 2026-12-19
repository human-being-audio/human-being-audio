// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "vt/telemetry.h"

#include <hba/host/telemetry_channel.h>

namespace vt {

using TelemetryChannel = hba::host::TelemetryChannel<TelemetrySnapshot>;

} // namespace vt
