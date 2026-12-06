#include "UtilityTestAssertions.h"

#include "Utility/Data/Structs/UtilityBucket.h"
#include "Utility/Data/Structs/UtilityCandidateDiagnostic.h"
#include "Utility/Data/Structs/UtilityConsideration.h"
#include "Utility/UtilityEvaluator.h"

#include "Misc/AutomationTest.h"

#include <array>
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Utility::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityValidationTest, "NexusAI.Utility.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityValidationTest::RunTest(const FString&)
{
	constexpr FUtilityValue NaN = std::numeric_limits<FUtilityValue>::quiet_NaN();
	constexpr FUtilityValue Infinity = std::numeric_limits<FUtilityValue>::infinity();
	std::array<FUtilityBucket, 2> Buckets{{{2, 0.0}, {1, 0.0}}};
	std::array<FUtilityCandidate, 2> Candidates{
		FUtilityTestAssertions::MakeCandidate({1}), FUtilityTestAssertions::MakeCandidate({2})};
	std::array<FUtilityCandidateDiagnostic, 2> Diagnostics;
	FUtilityRequest Request{
		.Buckets = Buckets, .Candidates = Candidates, .Diagnostics = std::span{Diagnostics}.first(1)};

	FUtilityTestAssertions::ExpectValidation(*this, Request, {EUtilityValidationReason::DiagnosticsLength});
	Request.Diagnostics = Diagnostics;

	Buckets.back().Rank = 2;
	FUtilityTestAssertions::ExpectValidation(*this, Request, {EUtilityValidationReason::BucketRankOrder, 1});
	Buckets.back().Rank = 3;
	FUtilityTestAssertions::ExpectValidation(*this, Request, {EUtilityValidationReason::BucketRankOrder, 1});
	Buckets.back().Rank = 1;

	constexpr std::array<FUtilityScore, 4> InvalidThresholds{-0.25, 2.25, NaN, Infinity};
	for (const FUtilityScore Threshold : InvalidThresholds)
	{
		Buckets.front().Threshold = Threshold;
		FUtilityTestAssertions::ExpectValidation(*this, Request, {EUtilityValidationReason::BucketThreshold, 0});
	}
	Buckets.front().Threshold = 0.0;

	Request.Commitment = FUtilityCommitment{};
	constexpr std::array<FUtilityValue, 4> InvalidUnitValues{-0.25F, 1.25F, NaN, Infinity};
	for (const FUtilityValue Invalid : InvalidUnitValues)
	{
		Request.Commitment->InertiaBonus = Invalid;
		FUtilityTestAssertions::ExpectValidation(*this, Request, {EUtilityValidationReason::InertiaBonus});
		Request.Commitment->InertiaBonus = 0.0F;
		Request.Commitment->SwitchMargin = Invalid;
		FUtilityTestAssertions::ExpectValidation(*this, Request, {EUtilityValidationReason::SwitchMargin});
	}
	Request.Commitment.reset();

	Candidates.back().Key = Candidates.front().Key;
	FUtilityTestAssertions::ExpectValidation(*this, Request, {EUtilityValidationReason::CandidateKeyOrder, 1});
	Candidates.back().Key.OptionId = 0;
	FUtilityTestAssertions::ExpectValidation(*this, Request, {EUtilityValidationReason::CandidateKeyOrder, 1});
	Candidates.back().Key.OptionId = 2;

	Candidates.back().BucketIndex = Buckets.size();
	FUtilityTestAssertions::ExpectValidation(*this, Request, {EUtilityValidationReason::BucketIndex, 1});
	Candidates.back().BucketIndex = 0;

	Candidates.back().bIsEligible = false;
	for (const FUtilityValue Invalid : InvalidUnitValues)
	{
		Candidates.back().Weight = Invalid;
		FUtilityTestAssertions::ExpectValidation(*this, Request, {EUtilityValidationReason::Weight, 1});
	}
	Candidates.back().Weight = 1.0F;

	constexpr std::array<FUtilityConsideration, FUtilityCandidate::MaxConsiderations + 1> TooMany{};
	Candidates.back().Considerations = TooMany;
	FUtilityTestAssertions::ExpectValidation(*this, Request, {EUtilityValidationReason::ConsiderationCount, 1});

	std::array<FUtilityConsideration, 1> Input;
	Candidates.back().Considerations = Input;
	constexpr std::array<FUtilityConsideration, 4> InvalidBounds{{
		{.Min = 1.0F, .Max = 1.0F},
		{.Min = 2.0F, .Max = 1.0F},
		{.Min = NaN},
		{.Max = Infinity},
	}};
	for (const FUtilityConsideration& Invalid : InvalidBounds)
	{
		Input.front() = Invalid;
		FUtilityTestAssertions::ExpectValidation(*this, Request, {EUtilityValidationReason::ConsiderationBounds, 1, 0});
	}

	std::array<FUtilityValue, 2> Samples{0.25F, 0.5F};
	Input.front() = FUtilityConsideration{.CurveSamples = std::span{Samples}.first(1)};
	FUtilityTestAssertions::ExpectValidation(*this, Request, {EUtilityValidationReason::CurveSampleCount, 1, 0});
	Input.front().CurveSamples = Samples;
	for (const FUtilityValue Invalid : InvalidUnitValues)
	{
		Samples.back() = Invalid;
		FUtilityTestAssertions::ExpectValidation(*this, Request, {EUtilityValidationReason::CurveSampleValue, 1, 0, 1});
	}
	Samples.back() = 0.5F;

	Candidates.back().Weight = 1.25F;
	Buckets.front().Threshold = -0.5;
	FUtilityTestAssertions::ExpectValidation(*this, Request, {EUtilityValidationReason::BucketThreshold, 0});
	return true;
}
}

#endif
