// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
namespace allocation_observer {
extern bool armed, hit;
extern std::size_t observed, failAt, live;
// Single-threaded only. Assertions/setup must be outside this scope.
struct Scope final {
    explicit Scope(std::size_t ordinal = 0) noexcept;
    ~Scope();
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
};
}
