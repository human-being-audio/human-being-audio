// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "vl/engine.h"

#include <hba/host/telemetry_channel.h>

namespace vl {

using TelemetryChannel = hba::host::TelemetryChannel<TelemetrySnapshot>;

} // namespace vl
