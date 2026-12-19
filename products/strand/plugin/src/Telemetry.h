// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "sn/telemetry.h"

#include <hba/host/telemetry_channel.h>

namespace sn {

using TelemetryChannel = hba::host::TelemetryChannel<TelemetrySnapshot>;

} // namespace sn
