// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "ct/telemetry.h"

#include <hba/host/telemetry_channel.h>

namespace ct {

using TelemetryChannel = hba::host::TelemetryChannel<TelemetrySnapshot>;

} // namespace ct
