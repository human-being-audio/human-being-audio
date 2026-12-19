// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "tg/engine.h"

#include <hba/host/telemetry_channel.h>

namespace tg {

using TelemetryChannel = hba::host::TelemetryChannel<TelemetrySnapshot>;

} // namespace tg
