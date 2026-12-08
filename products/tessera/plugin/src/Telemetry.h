// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "ts/telemetry.h"

#include <hba/host/telemetry_channel.h>

namespace ts {

using TelemetryChannel = hba::host::TelemetryChannel<TelemetrySnapshot>;

} // namespace ts
