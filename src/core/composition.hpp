// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <concepts>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace deluge::core {

enum class ValidationError {
    OutOfRange, Overflow, SustainOnset, OnsetOutsideLoop,
    DuplicateNoteId, DuplicateOnset, SustainCollision
};

// Exactly the standard signed/unsigned integer types supported by std::in_range.
// Plain/wide/UTF characters and bool are not numeric boundary inputs.
template <typename T>
concept BoundaryInteger =
    std::same_as<std::remove_cv_t<T>, signed char> ||
    std::same_as<std::remove_cv_t<T>, unsigned char> ||
    std::same_as<std::remove_cv_t<T>, short> ||
    std::same_as<std::remove_cv_t<T>, unsigned short> ||
    std::same_as<std::remove_cv_t<T>, int> ||
    std::same_as<std::remove_cv_t<T>, unsigned int> ||
    std::same_as<std::remove_cv_t<T>, long> ||
    std::same_as<std::remove_cv_t<T>, unsigned long> ||
    std::same_as<std::remove_cv_t<T>, long long> ||
    std::same_as<std::remove_cv_t<T>, unsigned long long>;

// Check the ORIGINAL input type before any narrowing, on both 32- and 64-bit hosts.
// Tags deliberately prevent interchange of equally represented domain values.
template <typename Tag, typename Storage, Storage Minimum, Storage Maximum>
class CheckedValue final {
public:
    template <BoundaryInteger Input>
    static constexpr std::expected<CheckedValue, ValidationError> create(Input input) {
        if (!std::in_range<Storage>(input)) {
            return std::unexpected(ValidationError::OutOfRange);
        }
        auto value = static_cast<Storage>(input);
        if (value < Minimum || value > Maximum) {
            return std::unexpected(ValidationError::OutOfRange);
        }
        return CheckedValue(value);
    }
    constexpr Storage value() const { return value_; }
    bool operator==(const CheckedValue&) const = default;
private:
    explicit constexpr CheckedValue(Storage value) : value_(value) {}
    Storage value_;
};

struct PositionTag;
struct DurationTag;
struct VelocityTag;
struct NoteIdTag;
struct ClipIdTag;
struct PitchTag;
struct PercentTag;
using TickPosition = CheckedValue<PositionTag, std::uint32_t, 0, UINT32_MAX>;
using TickDuration = CheckedValue<DurationTag, std::uint32_t, 1, UINT32_MAX>;
using Velocity = CheckedValue<VelocityTag, std::uint8_t, 1, 127>;
using NoteId = CheckedValue<NoteIdTag, std::uint32_t, 1, UINT32_MAX>;
using ClipId = CheckedValue<ClipIdTag, std::uint32_t, 1, UINT32_MAX>;
// Chromatic semitone index, not a MIDI wire value. Adapter limits are separate.
using Pitch = CheckedValue<PitchTag, std::int32_t, INT32_MIN, INT32_MAX>;

std::expected<TickPosition, ValidationError> advance(TickPosition, TickDuration);

struct Always final { bool operator==(const Always&) const = default; };
class Percent final {
public:
    template <BoundaryInteger Input>
    static constexpr std::expected<Percent, ValidationError> create(Input input) {
        auto checked = Units::create(input);
        if (!checked || checked->value() % 5 != 0) {
            return std::unexpected(ValidationError::OutOfRange);
        }
        return Percent(*checked);
    }
    constexpr std::uint8_t value() const { return units_.value(); }
    bool operator==(const Percent&) const = default;
private:
    using Units = CheckedValue<PercentTag, std::uint8_t, 5, 95>;
    explicit constexpr Percent(Units units) : units_(units) {}
    Units units_;
};
struct FreshPercent final { Percent percent; bool operator==(const FreshPercent&) const = default; };
struct LatchedPercent final { Percent percent; bool operator==(const LatchedPercent&) const = default; };
class Iteration final {
public:
    template <BoundaryInteger N, BoundaryInteger M>
    static constexpr std::expected<Iteration, ValidationError> create(N n, M m) {
        if (!std::in_range<std::uint8_t>(n) || !std::in_range<std::uint8_t>(m)) {
            return std::unexpected(ValidationError::OutOfRange);
        }
        auto numerator = static_cast<std::uint8_t>(n);
        auto denominator = static_cast<std::uint8_t>(m);
        if (denominator < 2 || denominator > 8 || numerator < 1 || numerator > denominator) {
            return std::unexpected(ValidationError::OutOfRange);
        }
        return Iteration(numerator, denominator);
    }
    constexpr std::uint8_t numerator() const { return n_; }
    constexpr std::uint8_t denominator() const { return m_; }
    bool operator==(const Iteration&) const = default;
private:
    constexpr Iteration(std::uint8_t n, std::uint8_t m) : n_(n), m_(m) {}
    std::uint8_t n_, m_;
};
using Condition = std::variant<Always, FreshPercent, LatchedPercent, Iteration>;

struct FiniteGate final { TickDuration duration; bool operator==(const FiniteGate&) const = default; };
struct SustainedLoop final { bool operator==(const SustainedLoop&) const = default; };
using Articulation = std::variant<FiniteGate, SustainedLoop>;

class Note final {
public:
    Note(const Note&) = default;
    Note(Note&&) = default;
    Note& operator=(const Note&) = delete;
    Note& operator=(Note&&) = delete;
    static std::expected<Note, ValidationError> create(NoteId, TickPosition, Pitch, Velocity,
                                                      Articulation, Condition = Always{});
    NoteId id() const { return id_; }
    TickPosition onset() const { return onset_; }
    Pitch pitch() const { return pitch_; }
    Velocity velocity() const { return velocity_; }
    Articulation articulation() const { return articulation_; }
    Condition condition() const { return condition_; }
    bool operator==(const Note&) const = default;
private:
    Note(NoteId, TickPosition, Pitch, Velocity, Articulation, Condition);
    NoteId id_;
    TickPosition onset_;
    Pitch pitch_;
    Velocity velocity_;
    Articulation articulation_;
    Condition condition_;
};

class Clip final {
public:
    Clip(const Clip&) = default;
    Clip(Clip&&) = default;
    Clip& operator=(const Clip&) = delete;
    Clip& operator=(Clip&&) = delete;
    // Copies authored input; never adopts a caller-owned mutable buffer.
    static std::expected<Clip, ValidationError> create(ClipId, TickDuration loopLength,
                                                      std::span<const Note> notes);
    ClipId id() const { return id_; }
    TickDuration loopLength() const { return loopLength_; }
    std::span<const Note> notes() const & { return notes_; }
    std::span<const Note> notes() const && = delete;
    bool operator==(const Clip&) const = default;
private:
    Clip(ClipId, TickDuration, std::span<const Note>);
    ClipId id_;
    TickDuration loopLength_;
    std::vector<Note> notes_;
};

} // namespace deluge::core
