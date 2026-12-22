// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "vl/engine.h"

#include <hba/host/telemetry_channel.h>

namespace vl {

using TelemetryChannel = hba::host::TelemetryChannel<TelemetrySnapshot>;

} // namespace vl
