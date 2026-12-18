// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>

namespace hba::core::test {

// Link hba_allocation_probe only into a test executable. Each scope on this thread records
// all new/delete traffic inside it, including its nested scopes. bytes() counts requests, not RSS.
class Allocations {
  public:
    Allocations() noexcept;
    ~Allocations();
    Allocations(const Allocations&) = delete;
    Allocations& operator=(const Allocations&) = delete;

    std::size_t allocated() const noexcept { return acquired_; }
    std::size_t freed() const noexcept { return released_; }
    std::size_t bytes() const noexcept { return bytes_; }

    static void acquire(std::size_t bytes) noexcept;
    static void release() noexcept;

  private:
    Allocations* outer_;
    std::size_t acquired_ = 0;
    std::size_t released_ = 0;
    std::size_t bytes_ = 0;
};

} // namespace hba::core::test
