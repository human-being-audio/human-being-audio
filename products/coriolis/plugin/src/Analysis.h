// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "co/telemetry.h"
#include "co/ui/model.h"

#include <hba/host/telemetry_channel.h>

namespace co {

class Analysis {
  public:
    Analysis();

    void setTelemetry(const TelemetrySnapshot& snapshot) noexcept { telemetry_.publish(snapshot); }
    void update(ui::Visuals& visuals, float secondsSinceLastUpdate);

  private:
    hba::host::TelemetryChannel<TelemetrySnapshot> telemetry_;
};

} // namespace co
