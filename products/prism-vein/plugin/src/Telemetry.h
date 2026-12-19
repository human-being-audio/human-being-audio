// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "pv/telemetry.h"

#include <hba/host/telemetry_channel.h>

namespace pv {

using TelemetryChannel = hba::host::TelemetryChannel<TelemetrySnapshot>;

} // namespace pv
