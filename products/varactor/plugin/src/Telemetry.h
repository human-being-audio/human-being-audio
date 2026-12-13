// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "vr/telemetry.h"

#include <hba/host/telemetry_channel.h>

namespace vr {

using TelemetryChannel = hba::host::TelemetryChannel<TelemetrySnapshot>;

} // namespace vr
