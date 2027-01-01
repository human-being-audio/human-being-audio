// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_core/juce_core.h>

namespace hba::host {

// start() can re-enter the lock on the test thread. The worker cannot take its request until this scope ends.
class PendingWav {
  public:
    template <class Exporter> explicit PendingWav(Exporter& exporter) : hold_(exporter.worker_.lock_) {}

  private:
    juce::ScopedLock hold_;
};

} // namespace hba::host
