// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "hx/telemetry.h"

#include <hba/host/telemetry_channel.h>

namespace hx {

using TelemetryChannel = hba::host::TelemetryChannel<TelemetrySnapshot>;

} // namespace hx
