// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "project.hpp"
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <vector>

namespace deluge::core {

struct ParameterIdTag;
using ParameterId = CheckedValue<ParameterIdTag, std::uint16_t, 1, UINT16_MAX>;

struct ParameterEntry final {
    ParameterId id;
    std::int32_t value;
    bool operator==(const ParameterEntry&) const = default;
};

enum class ParameterError {
    DuplicateParameterId,
    MissingParameter,
    StaleTable,
    WrongScope
};

// Pure immutable sorted table of checked ParameterId -> int32_t values.
class ParameterTable final {
public:
    static ParameterTable empty() { return ParameterTable({}); }
    static std::expected<ParameterTable, ParameterError> create(
        std::span<const ParameterEntry> entries);

    std::optional<std::int32_t> find(ParameterId id) const noexcept;
    std::span<const ParameterEntry> entries() const & noexcept { return entries_; }
    std::span<const ParameterEntry> entries() const && = delete;
    bool emptyTable() const noexcept { return entries_.empty(); }
    bool operator==(const ParameterTable&) const = default;

private:
    explicit ParameterTable(std::vector<ParameterEntry> entries) : entries_(std::move(entries)) {}
    std::vector<ParameterEntry> entries_;
};

struct ParameterChangeSet final {
    ParameterTable before;
    ParameterTable after;

    std::expected<ParameterTable, ParameterError> undo(const ParameterTable& current) const;
    std::expected<ParameterTable, ParameterError> redo(const ParameterTable& current) const;
    bool operator==(const ParameterChangeSet&) const = default;
};

ParameterChangeSet setParameter(const ParameterTable& current, ParameterId id, std::int32_t value);
std::expected<ParameterChangeSet, ParameterError> clearParameter(
    const ParameterTable& current, ParameterId id);

// Explicit ownership scopes for official 4.x parameter inheritance:
// DrumRow override > Clip override > Track base.
struct TrackBaseParameters final {
    TrackId track;
    ParameterTable values;
    bool operator==(const TrackBaseParameters&) const = default;
};

struct ClipParameterOverrides final {
    TrackId track;
    ClipId clip;
    ParameterTable values;
    bool operator==(const ClipParameterOverrides&) const = default;
};

struct DrumRowParameterOverrides final {
    TrackId track;
    ClipId clip;
    DrumRowId row;
    ParameterTable values;
    bool operator==(const DrumRowParameterOverrides&) const = default;
};

enum class ParameterSource : std::uint8_t {
    TrackBase = 0,
    ClipOverride = 1,
    DrumRowOverride = 2
};

struct ResolvedParameter final {
    ParameterId id;
    std::int32_t value;
    ParameterSource source;
    bool operator==(const ResolvedParameter&) const = default;
};

std::expected<std::optional<ResolvedParameter>, ParameterError> resolveParameter(
    ParameterId id,
    const TrackBaseParameters& trackBase,
    const ClipParameterOverrides& clipOverrides,
    const std::optional<DrumRowParameterOverrides>& rowOverrides = std::nullopt);

std::expected<ParameterTable, ParameterError> resolveEffectiveParameters(
    const TrackBaseParameters& trackBase,
    const ClipParameterOverrides& clipOverrides,
    const std::optional<DrumRowParameterOverrides>& rowOverrides = std::nullopt);

} // namespace deluge::core
