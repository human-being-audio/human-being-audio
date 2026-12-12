// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "sn/telemetry.h"

#include <hba/host/telemetry_channel.h>

namespace sn {

using TelemetryChannel = hba::host::TelemetryChannel<TelemetrySnapshot>;

} // namespace sn
