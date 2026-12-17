// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include <cstddef>

namespace kd::test {
// Counts this thread's heap allocations and frees while it lives. The engine tests replace the global operator new
// and operator delete to count.
class Allocations {
  public:
    Allocations();
    ~Allocations();
    Allocations(const Allocations&) = delete;
    Allocations& operator=(const Allocations&) = delete;
    std::size_t allocated() const;
    std::size_t freed() const;
    // The bytes those allocations asked for.
    std::size_t bytes() const;

  private:
    std::size_t allocatedBefore, freedBefore, bytesBefore;
};
} // namespace kd::test
