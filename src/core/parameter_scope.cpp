// SPDX-License-Identifier: GPL-3.0-or-later
#include "parameter_scope.hpp"
#include <algorithm>

namespace deluge::core {

std::expected<ParameterTable, ParameterError> ParameterTable::create(
    std::span<const ParameterEntry> entries) {
    std::vector<ParameterEntry> sorted(entries.begin(), entries.end());
    std::sort(sorted.begin(), sorted.end(), [](const ParameterEntry& a, const ParameterEntry& b) {
        return a.id.value() < b.id.value();
    });
    for (std::size_t i = 1; i < sorted.size(); ++i) {
        if (sorted[i].id == sorted[i - 1].id) {
            return std::unexpected(ParameterError::DuplicateParameterId);
        }
    }
    return ParameterTable(std::move(sorted));
}

std::optional<std::int32_t> ParameterTable::find(ParameterId id) const noexcept {
    const auto it = std::lower_bound(
        entries_.begin(), entries_.end(), id.value(),
        [](const ParameterEntry& e, std::uint16_t key) { return e.id.value() < key; });
    if (it != entries_.end() && it->id == id) {
        return it->value;
    }
    return std::nullopt;
}

std::expected<ParameterTable, ParameterError> ParameterChangeSet::undo(
    const ParameterTable& current) const {
    if (current != after) return std::unexpected(ParameterError::StaleTable);
    return before;
}

std::expected<ParameterTable, ParameterError> ParameterChangeSet::redo(
    const ParameterTable& current) const {
    if (current != before) return std::unexpected(ParameterError::StaleTable);
    return after;
}

ParameterChangeSet setParameter(const ParameterTable& current, ParameterId id, std::int32_t value) {
    std::vector<ParameterEntry> next(current.entries().begin(), current.entries().end());
    const auto it = std::lower_bound(
        next.begin(), next.end(), id.value(),
        [](const ParameterEntry& e, std::uint16_t key) { return e.id.value() < key; });
    if (it != next.end() && it->id == id) {
        it->value = value;
    } else {
        next.insert(it, ParameterEntry{id, value});
    }
    auto after = ParameterTable::create(next);
    return ParameterChangeSet{current, *after};
}

std::expected<ParameterChangeSet, ParameterError> clearParameter(
    const ParameterTable& current, ParameterId id) {
    std::vector<ParameterEntry> next(current.entries().begin(), current.entries().end());
    const auto it = std::lower_bound(
        next.begin(), next.end(), id.value(),
        [](const ParameterEntry& e, std::uint16_t key) { return e.id.value() < key; });
    if (it == next.end() || it->id != id) {
        return std::unexpected(ParameterError::MissingParameter);
    }
    next.erase(it);
    auto after = ParameterTable::create(next);
    return ParameterChangeSet{current, *after};
}

namespace {
bool scopesMatch(
    const TrackBaseParameters& trackBase,
    const ClipParameterOverrides& clipOverrides,
    const std::optional<DrumRowParameterOverrides>& rowOverrides) noexcept {
    if (clipOverrides.track != trackBase.track) return false;
    if (rowOverrides.has_value()) {
        if (rowOverrides->track != trackBase.track || rowOverrides->clip != clipOverrides.clip) {
            return false;
        }
    }
    return true;
}
} // namespace

std::expected<std::optional<ResolvedParameter>, ParameterError> resolveParameter(
    ParameterId id,
    const TrackBaseParameters& trackBase,
    const ClipParameterOverrides& clipOverrides,
    const std::optional<DrumRowParameterOverrides>& rowOverrides) {
    if (!scopesMatch(trackBase, clipOverrides, rowOverrides)) {
        return std::unexpected(ParameterError::WrongScope);
    }
    if (rowOverrides.has_value()) {
        if (const auto v = rowOverrides->values.find(id)) {
            return std::optional<ResolvedParameter>{
                ResolvedParameter{id, *v, ParameterSource::DrumRowOverride}};
        }
    }
    if (const auto v = clipOverrides.values.find(id)) {
        return std::optional<ResolvedParameter>{
            ResolvedParameter{id, *v, ParameterSource::ClipOverride}};
    }
    if (const auto v = trackBase.values.find(id)) {
        return std::optional<ResolvedParameter>{
            ResolvedParameter{id, *v, ParameterSource::TrackBase}};
    }
    return std::optional<ResolvedParameter>{std::nullopt};
}

std::expected<ParameterTable, ParameterError> resolveEffectiveParameters(
    const TrackBaseParameters& trackBase,
    const ClipParameterOverrides& clipOverrides,
    const std::optional<DrumRowParameterOverrides>& rowOverrides) {
    if (!scopesMatch(trackBase, clipOverrides, rowOverrides)) {
        return std::unexpected(ParameterError::WrongScope);
    }
    ParameterTable merged = trackBase.values;
    for (const auto& entry : clipOverrides.values.entries()) {
        merged = setParameter(merged, entry.id, entry.value).after;
    }
    if (rowOverrides.has_value()) {
        for (const auto& entry : rowOverrides->values.entries()) {
            merged = setParameter(merged, entry.id, entry.value).after;
        }
    }
    return merged;
}

} // namespace deluge::core
