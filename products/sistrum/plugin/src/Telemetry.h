// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "ss/telemetry.h"

#include <hba/host/telemetry_channel.h>

namespace ss {

using TelemetryChannel = hba::host::TelemetryChannel<Telemetry>;

} // namespace ss
