// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "ss/telemetry.h"

#include <hba/host/telemetry_channel.h>

namespace ss {

using TelemetryChannel = hba::host::TelemetryChannel<Telemetry>;

} // namespace ss
