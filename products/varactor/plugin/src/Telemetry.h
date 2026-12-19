// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "vr/telemetry.h"

#include <hba/host/telemetry_channel.h>

namespace vr {

using TelemetryChannel = hba::host::TelemetryChannel<TelemetrySnapshot>;

} // namespace vr
