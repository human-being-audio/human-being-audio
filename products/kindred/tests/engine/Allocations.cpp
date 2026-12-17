// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Allocations.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <new>
#if defined(_WIN32)
#include <malloc.h>
#endif

namespace {
thread_local int scopes = 0;
thread_local std::size_t allocations = 0, frees = 0, asked = 0;
void* allocate(std::size_t size, std::size_t align) {
    if (scopes > 0) {
        ++allocations;
        asked += size;
    }
    if (align <= alignof(std::max_align_t)) {
        if (auto* memory = std::malloc(size ? size : 1))
            return memory;
        throw std::bad_alloc();
    }
    const std::size_t rounded = (std::max<std::size_t>(size, 1) + align - 1) / align * align;
#if defined(_WIN32)
    if (auto* memory = _aligned_malloc(rounded, align))
        return memory;
#else
    void* memory = nullptr;
    if (posix_memalign(&memory, align, rounded) == 0 && memory)
        return memory;
#endif
    throw std::bad_alloc();
}
void release(void* memory, std::size_t align) noexcept {
    if (memory && scopes > 0)
        ++frees;
#if defined(_WIN32)
    if (align > alignof(std::max_align_t)) {
        _aligned_free(memory);
        return;
    }
#endif
    (void)align;
    std::free(memory);
}
} // namespace

void* operator new(std::size_t size) { return allocate(size, alignof(std::max_align_t)); }
void* operator new(std::size_t size, std::align_val_t align) { return allocate(size, static_cast<std::size_t>(align)); }
void operator delete(void* memory) noexcept { release(memory, alignof(std::max_align_t)); }
void operator delete(void* memory, std::size_t) noexcept { release(memory, alignof(std::max_align_t)); }
void operator delete(void* memory, std::align_val_t align) noexcept {
    release(memory, static_cast<std::size_t>(align));
}
void operator delete(void* memory, std::size_t, std::align_val_t align) noexcept {
    release(memory, static_cast<std::size_t>(align));
}

namespace kd::test {
Allocations::Allocations() : allocatedBefore(allocations), freedBefore(frees), bytesBefore(asked) { ++scopes; }
Allocations::~Allocations() { --scopes; }
std::size_t Allocations::allocated() const { return allocations - allocatedBefore; }
std::size_t Allocations::freed() const { return frees - freedBefore; }
std::size_t Allocations::bytes() const { return asked - bytesBefore; }
} // namespace kd::test
