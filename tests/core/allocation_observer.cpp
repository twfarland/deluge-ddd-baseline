// SPDX-License-Identifier: GPL-3.0-or-later
#include "allocation_observer.hpp"
#include <cstdlib>
#include <new>
#include <cassert>
namespace allocation_observer {
bool armed = false, hit = false;
std::size_t observed = 0, failAt = 0, live = 0;
Scope::Scope(std::size_t ordinal) noexcept {
    assert(!armed); observed = 0; failAt = ordinal; hit = false; armed = true;
}
Scope::~Scope() { armed = false; }
static void* allocate(std::size_t size, std::size_t alignment = 0) {
    if (armed && ++observed == failAt) { hit = true; throw std::bad_alloc(); }
    void* p = nullptr;
    if (alignment) {
        if (posix_memalign(&p, alignment, size ? size : 1) != 0) throw std::bad_alloc();
    } else p = std::malloc(size ? size : 1);
    if (!p) throw std::bad_alloc();
    ++live;
    return p;
}
static void release(void* p) noexcept { if (p) { assert(live > 0); --live; std::free(p); } }
}
void* operator new(std::size_t n) { return allocation_observer::allocate(n); }
void* operator new[](std::size_t n) { return allocation_observer::allocate(n); }
void operator delete(void* p) noexcept { allocation_observer::release(p); }
void operator delete[](void* p) noexcept { allocation_observer::release(p); }
void operator delete(void* p, std::size_t) noexcept { allocation_observer::release(p); }
void operator delete[](void* p, std::size_t) noexcept { allocation_observer::release(p); }
void* operator new(std::size_t n, std::align_val_t a) { return allocation_observer::allocate(n, static_cast<std::size_t>(a)); }
void* operator new[](std::size_t n, std::align_val_t a) { return allocation_observer::allocate(n, static_cast<std::size_t>(a)); }
void operator delete(void* p, std::align_val_t) noexcept { allocation_observer::release(p); }
void operator delete[](void* p, std::align_val_t) noexcept { allocation_observer::release(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { allocation_observer::release(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { allocation_observer::release(p); }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept { try { return ::operator new(n); } catch (...) { return nullptr; } }
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept { try { return ::operator new[](n); } catch (...) { return nullptr; } }
void operator delete(void* p, const std::nothrow_t&) noexcept { ::operator delete(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { ::operator delete[](p); }
void* operator new(std::size_t n, std::align_val_t a, const std::nothrow_t&) noexcept { try { return ::operator new(n, a); } catch (...) { return nullptr; } }
void* operator new[](std::size_t n, std::align_val_t a, const std::nothrow_t&) noexcept { try { return ::operator new[](n, a); } catch (...) { return nullptr; } }
void operator delete(void* p, std::align_val_t a, const std::nothrow_t&) noexcept { ::operator delete(p, a); }
void operator delete[](void* p, std::align_val_t a, const std::nothrow_t&) noexcept { ::operator delete[](p, a); }
