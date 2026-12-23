// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "vn/telemetry.h"

#include <hba/host/telemetry_channel.h>

namespace vn {

using TelemetryChannel = hba::host::TelemetryChannel<TelemetrySnapshot>;

} // namespace vn
