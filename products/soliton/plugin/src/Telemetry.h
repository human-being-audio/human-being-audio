// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "so/telemetry.h"

#include <hba/host/telemetry_channel.h>

namespace so {

using TelemetryChannel = hba::host::TelemetryChannel<TelemetrySnapshot>;

} // namespace so
