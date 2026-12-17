// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/core/test/allocations.h>

#include <cstdlib>
#include <new>
#ifdef _WIN32
#include <malloc.h>
#endif

namespace hba::core::test {
namespace {
thread_local Allocations* current = nullptr;
}

Allocations::Allocations() noexcept : outer_(current) { current = this; }
Allocations::~Allocations() { current = outer_; }

void Allocations::acquire(std::size_t bytes) noexcept {
    for (auto* p = current; p; p = p->outer_) {
        ++p->acquired_;
        p->bytes_ += bytes;
    }
}
void Allocations::release() noexcept {
    for (auto* p = current; p; p = p->outer_)
        ++p->released_;
}
} // namespace hba::core::test

namespace {
void* record(void* p, std::size_t size) {
    if (!p)
        throw std::bad_alloc{};
    hba::core::test::Allocations::acquire(size);
    return p;
}
} // namespace

void* operator new(std::size_t n) { return record(std::malloc(n == 0 ? 1 : n), n); }
void operator delete(void* p) noexcept {
    if (p)
        hba::core::test::Allocations::release();
    std::free(p);
}

void* operator new(std::size_t n, std::align_val_t alignment) {
    const auto bytes = n == 0 ? 1 : n;
    const auto a = static_cast<std::size_t>(alignment);
#ifdef _WIN32
    return record(_aligned_malloc(bytes, a), n);
#else
    void* p = nullptr;
    if (posix_memalign(&p, a < sizeof(void*) ? sizeof(void*) : a, bytes) != 0)
        throw std::bad_alloc{};
    return record(p, n);
#endif
}
void operator delete(void* p, std::align_val_t) noexcept {
#ifdef _WIN32
    if (p)
        hba::core::test::Allocations::release();
    _aligned_free(p);
#else
    ::operator delete(p);
#endif
}

// Keep arrays and sized deallocation on the same paths on every standard library.
void* operator new[](std::size_t n) { return ::operator new(n); }
void* operator new[](std::size_t n, std::align_val_t a) { return ::operator new(n, a); }
void operator delete[](void* p) noexcept { ::operator delete(p); }
void operator delete[](void* p, std::align_val_t a) noexcept { ::operator delete(p, a); }
void operator delete(void* p, std::size_t) noexcept { ::operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { ::operator delete(p); }
void operator delete(void* p, std::size_t, std::align_val_t a) noexcept { ::operator delete(p, a); }
void operator delete[](void* p, std::size_t, std::align_val_t a) noexcept { ::operator delete(p, a); }
