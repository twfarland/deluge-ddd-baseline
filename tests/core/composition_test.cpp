// SPDX-License-Identifier: GPL-3.0-or-later
#include "composition.hpp"
#include <array>
#include <limits>
#include <type_traits>
#include "CppUTest/TestHarness.h"
#include "CppUTest/CommandLineTestRunner.h"

using namespace deluge::core;

// CppUTest CHECK passes its argument to bool rather than contextually converting.
#define CHECK_VALUE(expression) CHECK((expression).has_value())

static_assert(!std::is_default_constructible_v<TickPosition>);
static_assert(!std::is_constructible_v<TickPosition, int>);
static_assert(!std::is_convertible_v<TickDuration, TickPosition>);
static_assert(!std::is_default_constructible_v<Velocity>);
static_assert(!std::is_default_constructible_v<NoteId>);
static_assert(!std::is_default_constructible_v<ClipId>);
static_assert(!std::is_default_constructible_v<Note>);
static_assert(!std::is_default_constructible_v<Clip>);
static_assert(!std::is_copy_assignable_v<Note> && !std::is_move_assignable_v<Note>);
static_assert(!std::is_copy_assignable_v<Clip> && !std::is_move_assignable_v<Clip>);
static_assert(!std::is_default_constructible_v<Percent>);
static_assert(!std::is_default_constructible_v<Iteration>);
static_assert(std::is_same_v<decltype(std::declval<const Clip&>().notes()), std::span<const Note>>);
static_assert(!std::is_reference_v<decltype(std::declval<Note>().articulation())>);
static_assert(!std::is_reference_v<decltype(std::declval<Note>().condition())>);

namespace {
// Borrowed views require a living lvalue owner, never a temporary Clip.
template <typename Owner>
constexpr bool exposesNotesView = requires(Owner&& owner) {
    std::forward<Owner>(owner).notes();
};
static_assert(exposesNotesView<Clip&> && exposesNotesView<const Clip&>);
static_assert(!exposesNotesView<Clip&&> && !exposesNotesView<const Clip&&>);

// Requires-expressions verify rejection at the API boundary, not a body error.
template <typename T>
constexpr bool acceptsBoundaryInput =
    requires(T input) { TickPosition::create(input); } &&
    requires(T input) { TickDuration::create(input); } &&
    requires(T input) { Velocity::create(input); } &&
    requires(T input) { NoteId::create(input); } &&
    requires(T input) { ClipId::create(input); } &&
    requires(T input) { Pitch::create(input); } &&
    requires(T input) { Percent::create(input); } &&
    requires(T input) { Iteration::create(input, 2); } &&
    requires(T input) { Iteration::create(1, input); };
template <typename T>
constexpr bool rejectsBoundaryInput =
    !BoundaryInteger<T> &&
    !requires(T input) { TickPosition::create(input); } &&
    !requires(T input) { TickDuration::create(input); } &&
    !requires(T input) { Velocity::create(input); } &&
    !requires(T input) { NoteId::create(input); } &&
    !requires(T input) { ClipId::create(input); } &&
    !requires(T input) { Pitch::create(input); } &&
    !requires(T input) { Percent::create(input); } &&
    !requires(T input) { Iteration::create(input, 2); } &&
    !requires(T input) { Iteration::create(1, input); };
static_assert(acceptsBoundaryInput<signed char> && acceptsBoundaryInput<unsigned char>);
static_assert(acceptsBoundaryInput<short> && acceptsBoundaryInput<unsigned short>);
static_assert(acceptsBoundaryInput<int> && acceptsBoundaryInput<unsigned int>);
static_assert(acceptsBoundaryInput<long> && acceptsBoundaryInput<unsigned long>);
static_assert(acceptsBoundaryInput<long long> && acceptsBoundaryInput<unsigned long long>);
static_assert(acceptsBoundaryInput<const int> && BoundaryInteger<const unsigned char>);
static_assert(rejectsBoundaryInput<bool> && rejectsBoundaryInput<char>);
static_assert(rejectsBoundaryInput<wchar_t> && rejectsBoundaryInput<char8_t>);
static_assert(rejectsBoundaryInput<char16_t> && rejectsBoundaryInput<char32_t>);
static_assert(rejectsBoundaryInput<float> && rejectsBoundaryInput<double>);
static_assert(rejectsBoundaryInput<int*> && rejectsBoundaryInput<ValidationError>);

TickPosition pos(std::uint32_t n) { return *TickPosition::create(n); }
TickDuration dur(std::uint32_t n) { return *TickDuration::create(n); }
Note finite(std::uint32_t id, std::uint32_t onset, std::int32_t pitch, std::uint32_t duration) {
    return *Note::create(*NoteId::create(id), pos(onset), *Pitch::create(pitch),
                         *Velocity::create(100), FiniteGate{dur(duration)});
}
Note sustained(std::uint32_t id, std::int32_t pitch, Condition condition = Always{}) {
    return *Note::create(*NoteId::create(id), pos(0), *Pitch::create(pitch),
                         *Velocity::create(100), SustainedLoop{}, condition);
}
auto clip(std::span<const Note> notes, std::uint32_t loop = 96) {
    return Clip::create(*ClipId::create(1), dur(loop), notes);
}
template <typename Result>
void error(const Result& result, ValidationError expected) {
    CHECK_FALSE(result.has_value());
    if (!result) LONGS_EQUAL(static_cast<int>(expected), static_cast<int>(result.error()));
}
}

TEST_GROUP(Values) {};
TEST(Values, SignedAndUnsignedByteInputsCheckBeforeNarrowing) {
    const auto negative = std::numeric_limits<signed char>::min();
    const auto maximum = std::numeric_limits<unsigned char>::max();
    CHECK_FALSE(TickPosition::create(negative));
    CHECK_FALSE(TickDuration::create(negative));
    CHECK_FALSE(Velocity::create(negative));
    CHECK_FALSE(NoteId::create(negative));
    CHECK_FALSE(ClipId::create(negative));
    LONGS_EQUAL(negative, Pitch::create(negative)->value());
    LONGS_EQUAL(maximum, TickPosition::create(maximum)->value());
    LONGS_EQUAL(maximum, TickDuration::create(maximum)->value());
    LONGS_EQUAL(maximum, NoteId::create(maximum)->value());
    LONGS_EQUAL(maximum, ClipId::create(maximum)->value());
    CHECK_VALUE(Velocity::create(static_cast<signed char>(127)));
    CHECK_FALSE(Velocity::create(static_cast<unsigned char>(128)));
    CHECK_FALSE(TickDuration::create(static_cast<unsigned char>(0)));
    CHECK_FALSE(NoteId::create(static_cast<signed char>(0)));
    CHECK_FALSE(ClipId::create(static_cast<unsigned char>(0)));
    CHECK_VALUE(Percent::create(static_cast<unsigned char>(95)));
    CHECK_FALSE(Percent::create(negative));
    CHECK_FALSE(Percent::create(maximum));
    CHECK_VALUE(Iteration::create(static_cast<signed char>(1), static_cast<unsigned char>(2)));
    CHECK_FALSE(Iteration::create(negative, static_cast<unsigned char>(2)));
    CHECK_FALSE(Iteration::create(static_cast<signed char>(1), maximum));
}
TEST(Values, PositionChecksOriginalWideInput) {
    CHECK_VALUE(TickPosition::create(0));
    CHECK_VALUE(TickPosition::create(UINT32_MAX));
    CHECK_FALSE(TickPosition::create(-1));
    CHECK_FALSE(TickPosition::create(std::numeric_limits<std::int64_t>::min()));
    CHECK_FALSE(TickPosition::create(std::uint64_t{UINT32_MAX} + 1));
    CHECK_FALSE(TickPosition::create(std::numeric_limits<std::uint64_t>::max()));
}
TEST(Values, DurationIsPositiveAndDoesNotNarrow) {
    CHECK_VALUE(TickDuration::create(1));
    CHECK_VALUE(TickDuration::create(UINT32_MAX));
    CHECK_FALSE(TickDuration::create(0));
    CHECK_FALSE(TickDuration::create(-1));
    CHECK_FALSE(TickDuration::create(std::uint64_t{UINT32_MAX} + 1));
}
TEST(Values, VelocityRejectsZeroAndWrappedInputs) {
    CHECK_VALUE(Velocity::create(1));
    CHECK_VALUE(Velocity::create(127));
    for (int n : {-1, 0, 128, 256, 257}) CHECK_FALSE(Velocity::create(n));
    CHECK_FALSE(Velocity::create(std::numeric_limits<std::uint64_t>::max()));
}
TEST(Values, IdentitiesAreNonzeroAndDistinctTypes) {
    CHECK_VALUE(NoteId::create(1));
    CHECK_VALUE(ClipId::create(UINT32_MAX));
    CHECK_VALUE(NoteId::create(UINT32_MAX));
    CHECK_FALSE(NoteId::create(0));
    CHECK_FALSE(ClipId::create(0));
    CHECK_FALSE(NoteId::create(-1));
    CHECK_FALSE(ClipId::create(-1));
    CHECK_FALSE(NoteId::create(std::uint64_t{UINT32_MAX} + 1));
    CHECK_FALSE(ClipId::create(std::uint64_t{UINT32_MAX} + 1));
    static_assert(!std::is_convertible_v<NoteId, ClipId>);
}
TEST(Values, PitchIsNotLimitedToMidi) {
    CHECK_VALUE(Pitch::create(-200));
    CHECK_VALUE(Pitch::create(200));
    CHECK_VALUE(Pitch::create(INT32_MIN));
    CHECK_VALUE(Pitch::create(INT32_MAX));
    CHECK_FALSE(Pitch::create(std::int64_t{INT32_MIN} - 1));
    CHECK_FALSE(Pitch::create(std::int64_t{INT32_MAX} + 1));
    CHECK_FALSE(Pitch::create(std::numeric_limits<std::uint64_t>::max()));
}
TEST(Values, CheckedAdditionNeverWraps) {
    LONGS_EQUAL(UINT32_MAX, advance(pos(UINT32_MAX - 1), dur(1))->value());
    error(advance(pos(UINT32_MAX), dur(1)), ValidationError::Overflow);
    error(advance(pos(1), dur(UINT32_MAX)), ValidationError::Overflow);
    LONGS_EQUAL(96, advance(pos(0), dur(96))->value());
}
TEST(Values, PercentageAlternativesAreCheckedNotEvaluated) {
    for (int n = 0; n <= 100; ++n) {
        CHECK_EQUAL(n >= 5 && n <= 95 && n % 5 == 0, Percent::create(n).has_value());
    }
    CHECK_FALSE(Percent::create(-1));
    CHECK_FALSE(Percent::create(261));
    CHECK_FALSE(Percent::create(std::numeric_limits<std::uint64_t>::max()));
    Condition fresh = FreshPercent{*Percent::create(50)};
    Condition latched = LatchedPercent{*Percent::create(50)};
    CHECK(fresh != latched);
}
TEST(Values, All35OriginalIterationAlternativesAndInvalidBounds) {
    int count = 0;
    for (int m = 0; m <= 9; ++m) {
        for (int n = 0; n <= 10; ++n) {
            const bool valid = m >= 2 && m <= 8 && n >= 1 && n <= m;
            auto result = Iteration::create(n, m);
            CHECK_EQUAL(valid, result.has_value());
            if (result) {
                ++count;
                LONGS_EQUAL(n, result->numerator());
                LONGS_EQUAL(m, result->denominator());
            }
        }
    }
    LONGS_EQUAL(35, count);
    CHECK_FALSE(Iteration::create(-1, 2));
    CHECK_FALSE(Iteration::create(1, -2));
    CHECK_FALSE(Iteration::create(257, 258));
    CHECK_FALSE(Iteration::create(1, std::numeric_limits<std::uint64_t>::max()));
}

TEST_GROUP(Composition) {};
TEST(Composition, Core003OneAuthoredHeadAndFiniteTailNotRepeatedOnsets) {
    std::array notes{finite(1, 24, 60, 48)};
    auto result = clip(notes);
    CHECK_VALUE(result);
    LONGS_EQUAL(1, result->notes().size());
    LONGS_EQUAL(24, result->notes()[0].onset().value());
    LONGS_EQUAL(48, std::get<FiniteGate>(result->notes()[0].articulation()).duration.value());
}
TEST(Composition, Core004FullLengthFiniteDoesNotBecomeSustain) {
    auto finiteNote = finite(1, 0, 60, 96);
    auto sustainNote = sustained(1, 60);
    std::array finiteNotes{finiteNote};
    std::array sustainNotes{sustainNote};
    auto f = clip(finiteNotes);
    auto s = clip(sustainNotes);
    CHECK_VALUE(f); CHECK_VALUE(s);
    CHECK(std::holds_alternative<FiniteGate>(f->notes()[0].articulation()));
    CHECK(std::holds_alternative<SustainedLoop>(s->notes()[0].articulation()));
    CHECK(finiteNote != sustainNote);
}
TEST(Composition, FiniteCrossBoundaryAndMultipleLoopGatesRemainFinite) {
    std::array notes{finite(1, 90, 60, 12), finite(2, 0, 61, 250)};
    auto result = clip(notes);
    CHECK_VALUE(result);
    LONGS_EQUAL(102, advance(result->notes()[0].onset(),
                            std::get<FiniteGate>(result->notes()[0].articulation()).duration)->value());
    CHECK(std::holds_alternative<FiniteGate>(result->notes()[1].articulation()));
}
TEST(Composition, NoteRejectsEndpointOverflowAndNonzeroSustainOnset) {
    error(Note::create(*NoteId::create(1), pos(UINT32_MAX), *Pitch::create(60),
                       *Velocity::create(1), FiniteGate{dur(1)}), ValidationError::Overflow);
    error(Note::create(*NoteId::create(1), pos(1), *Pitch::create(60),
                       *Velocity::create(1), SustainedLoop{}), ValidationError::SustainOnset);
}
TEST(Composition, EmptyClipAndHalfOpenLoopBounds) {
    CHECK_VALUE(clip({}));
    std::array valid{finite(1, 95, 60, 1)};
    CHECK_VALUE(clip(valid));
    std::array atEnd{finite(1, 96, 60, 1)};
    error(clip(atEnd), ValidationError::OnsetOutsideLoop);
    std::array beyond{finite(1, 97, 60, 1)};
    error(clip(beyond), ValidationError::OnsetOutsideLoop);
    CHECK_VALUE(clip({}, UINT32_MAX));
    CHECK_VALUE(clip({}, 1));
}
TEST(Composition, DuplicateIdentitiesRejectedAcrossPitchesAndTimes) {
    std::array notes{finite(1, 0, 60, 1), finite(1, 20, 61, 1)};
    error(clip(notes), ValidationError::DuplicateNoteId);
}
TEST(Composition, SamePitchOnsetRejectedButChordsAllowed) {
    std::array duplicate{finite(1, 0, 60, 1), finite(2, 0, 60, 2)};
    error(clip(duplicate), ValidationError::DuplicateOnset);
    std::array chord{finite(1, 0, 60, 1), finite(2, 0, 64, 1)};
    CHECK_VALUE(clip(chord));
}
TEST(Composition, FiniteOverlapAllowedWithoutMergingOrSortingInput) {
    std::array notes{finite(2, 20, 60, 20), finite(1, 0, 60, 30)};
    auto result = clip(notes);
    CHECK_VALUE(result);
    LONGS_EQUAL(2, result->notes().size());
    LONGS_EQUAL(2, result->notes()[0].id().value());
    LONGS_EQUAL(1, result->notes()[1].id().value());
}
TEST(Composition, SustainExcludesOtherNotesOnItsPitchInEitherInputOrder) {
    std::array first{sustained(1, 60), finite(2, 20, 60, 1)};
    std::array last{first[1], first[0]};
    error(clip(first), ValidationError::SustainCollision);
    error(clip(last), ValidationError::SustainCollision);
    std::array chord{sustained(1, 60), sustained(2, 64)};
    CHECK_VALUE(clip(chord));
}
TEST(Composition, ConditionalSustainsAreValidAuthoredValues) {
    std::array notes{sustained(1, 60, FreshPercent{*Percent::create(30)}),
                     sustained(2, 61, LatchedPercent{*Percent::create(70)}),
                     sustained(3, 62, *Iteration::create(2, 3))};
    auto result = clip(notes);
    CHECK_VALUE(result);
    CHECK(std::holds_alternative<FreshPercent>(result->notes()[0].condition()));
    CHECK(std::holds_alternative<LatchedPercent>(result->notes()[1].condition()));
    CHECK(std::holds_alternative<Iteration>(result->notes()[2].condition()));
}
TEST(Composition, ClipOwnsCopyAndGettersCannotMutateAuthoredState) {
    std::vector<Note> input{finite(1, 0, 60, 20)};
    auto result = clip(input);
    CHECK_VALUE(result);
    input.clear();
    input.push_back(finite(2, 1, 61, 30));
    LONGS_EQUAL(1, result->notes()[0].id().value());
    auto gate = result->notes()[0].articulation();
    gate = SustainedLoop{};
    CHECK(std::holds_alternative<FiniteGate>(result->notes()[0].articulation()));
    auto copy = *result;
    CHECK(copy == *result);
    CHECK(copy.notes().data() != result->notes().data());
}
TEST(Composition, RejectionDoesNotMutateInputOrExistingClip) {
    const std::array valid{finite(1, 0, 60, 20), finite(2, 30, 60, 10)};
    auto original = clip(valid);
    auto snapshot = *original;
    const std::array input{valid[0], finite(1, 30, 60, 10)};
    error(clip(input), ValidationError::DuplicateNoteId);
    CHECK(*original == snapshot);
    LONGS_EQUAL(1, input[1].id().value());
}

int main(int argc, char** argv) {
    return CommandLineTestRunner::RunAllTests(argc, argv);
}
