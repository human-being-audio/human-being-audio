// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>

namespace livecut::engine::testing
{

// Calls `callback (context)` once, inside this thread's next heap allocation, so an
// ownership test can interleave another operation at that exact point.
class NextAllocation
{
public:
    NextAllocation (void (*callback) (void*), void* context);
    ~NextAllocation();
    NextAllocation (const NextAllocation&) = delete;
    NextAllocation& operator= (const NextAllocation&) = delete;
};

// Counts heap allocations made on this thread while it is alive. The test
// binary replaces the global operator new to do the counting.
class AllocationCounter
{
public:
    AllocationCounter();
    ~AllocationCounter();

    AllocationCounter (const AllocationCounter&) = delete;
    AllocationCounter& operator= (const AllocationCounter&) = delete;

    std::size_t count() const;
    std::size_t bytes() const;

  private:
    std::size_t startCount;
    std::size_t startBytes;
};

} // namespace livecut::engine::testing
