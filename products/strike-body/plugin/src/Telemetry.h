// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "sb/telemetry.h"

#include <hba/host/telemetry_channel.h>

namespace sb {

using TelemetryChannel = hba::host::TelemetryChannel<TelemetrySnapshot>;

} // namespace sb
