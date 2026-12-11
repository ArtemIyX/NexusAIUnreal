#include "Utility/Prepared/UtilityPreparedProfile.h"

#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "Utility/Data/Structs/UtilityBucket.h"
#include "Utility/Data/Structs/UtilityCandidate.h"
#include "Utility/Data/Structs/UtilityCandidateDiagnostic.h"
#include "Utility/Data/Structs/UtilityCandidateState.h"
#include "Utility/Data/Structs/UtilityConsideration.h"
#include "Utility/Prepared/UtilityPreparationLimits.h"
#include "Utility/UtilityEvaluator.h"

#include <array>
#include <cstdio>
#include <vector>

namespace Nexus::Utility::Tests
{
class FUtilityPreparationTest
{
public:
	[[nodiscard]] static bool CheckRecovery();
	[[nodiscard]] static bool CheckLimits();
	[[nodiscard]] static bool CheckEmpty();

private:
	using FLimits = FUtilityPreparationLimits;
	using FAllocation = RuntimeSupport::FFallibleAllocation;

	[[nodiscard]] static bool IsRejectionWithoutAllocation(FUtilityPreparedProfile& Profile,
		const FUtilityRequest& Request, EUtilityValidationReason Reason);
	[[nodiscard]] static bool CheckBucketAndCandidateLimits(FUtilityPreparedProfile& Profile);
	[[nodiscard]] static bool CheckCurveAndByteLimits(FUtilityPreparedProfile& Profile);
	[[nodiscard]] static bool IsSelection(const FUtilityResult& Result, FUtilityOptionId OptionId, FUtilityScore Score);
};

bool FUtilityPreparationTest::CheckRecovery()
{
	constexpr std::array<FUtilityBucket, 1> Buckets{{{1, 0.0}}};
	constexpr std::array<FUtilityCandidateState, 2> States{{{true, false}, {true, false}}};
	constexpr std::array<FUtilityValue, 2> Values{0.5F, 0.5F};
	std::array<FUtilityValue, 3> Curve{0.0F, 0.25F, 1.0F};
	const std::array<FUtilityConsideration, 2> Considerations{{
		{Values[0], 0.0F, 1.0F, Curve},
		{Values[1], 0.0F, 1.0F, std::span{Curve}.first(2)}
	}};
	std::array<FUtilityCandidate, 2> Candidates{{
		{{1, 0}, 0, true, false, 1.0F, std::span{Considerations}.first(1)},
		{{2, 0}, 0, true, false, 1.0F, std::span{Considerations}.last(1)}
	}};
	const FUtilityRequest Request{Buckets, Candidates};
	std::array<FUtilityCandidateDiagnostic, Candidates.size()> Diagnostics;
	const FUtilityPreparedInput Input{States, Values, {}, Diagnostics};
	constexpr FUtilityScore FirstScore = 0.25;
	constexpr FUtilityScore SecondScore = 0.125;
	FUtilityPreparedProfile Active;
	if (Active.Prepare(Request) || !IsSelection(FUtilityEvaluator::Evaluate(Request), 1, FirstScore)
		|| !IsSelection(Active.Evaluate(Input), 1, FirstScore) || !Diagnostics[1].Scores
		|| Diagnostics[1].Scores->Base != SecondScore)
	{
		std::fputs("Shared curve address with distinct lengths did not preserve both curves\n", stderr);
		return false;
	}

	Candidates[0].Weight = 0.0F;
	Curve[1] = 0.5F;
	FUtilityPreparedProfile Replacement;
	const std::size_t Before = FAllocation::AllocationAttempts();
	if (Replacement.Prepare(Request))
	{
		return false;
	}
	const std::size_t Allocations = FAllocation::AllocationAttempts() - Before;
	if (Allocations == 0)
	{
		return false;
	}
	Candidates[0].Weight = -1.0F;
	if (!IsRejectionWithoutAllocation(Active, Request, EUtilityValidationReason::Weight)
		|| !IsSelection(Active.Evaluate(Input), 1, FirstScore))
	{
		return false;
	}
	Candidates[0].Weight = 0.0F;
	for (std::size_t Index = 0; Index < Allocations; ++Index)
	{
		const RuntimeSupport::FAllocationFailureScope Failure(Index);
		const std::optional<FUtilityValidationFailure> Result = Active.Prepare(Request);
		const std::size_t BeforeEvaluate = FAllocation::AllocationAttempts();
		if (!Result || Result->Reason != EUtilityValidationReason::PreparedAllocationFailure
			|| !IsSelection(Active.Evaluate(Input), 1, FirstScore)
			|| !Diagnostics[1].Scores || Diagnostics[1].Scores->Base != SecondScore
			|| FAllocation::AllocationAttempts() != BeforeEvaluate)
		{
			std::fprintf(stderr, "Allocation failure at attempt %zu did not preserve the active profile\n", Index);
			return false;
		}
	}
	std::printf("Injected and recovered from %zu preparation allocation failures\n", Allocations);
	return !Active.Prepare(Request) && IsSelection(Active.Evaluate(Input), 2, FirstScore);
}

bool FUtilityPreparationTest::CheckLimits()
{
	FUtilityPreparedProfile Profile;
	return !Profile.Prepare({}) && CheckBucketAndCandidateLimits(Profile) && CheckCurveAndByteLimits(Profile)
		&& Profile.Evaluate({}).Status == EUtilityResultStatus::NoChoice;
}

bool FUtilityPreparationTest::CheckEmpty()
{
	FUtilityPreparedProfile Profile;
	const FUtilityResult Before = Profile.Evaluate({});
	return Before.Failure && Before.Failure->Reason == EUtilityValidationReason::PreparedProfileMissing
		&& !Profile.Prepare({}) && Profile.Evaluate({}).Status == EUtilityResultStatus::NoChoice;
}

bool FUtilityPreparationTest::CheckBucketAndCandidateLimits(FUtilityPreparedProfile& Profile)
{
	const std::vector<FUtilityBucket> ExcessBuckets(FLimits::MaxBuckets + 1);
	const std::vector<FUtilityCandidate> ExcessCandidates(FLimits::MaxCandidates + 1);
	return IsRejectionWithoutAllocation(Profile, {.Buckets = ExcessBuckets}, EUtilityValidationReason::PreparedBucketLimit)
		&& IsRejectionWithoutAllocation(Profile, {.Candidates = ExcessCandidates},
			EUtilityValidationReason::PreparedCandidateLimit);
}

bool FUtilityPreparationTest::CheckCurveAndByteLimits(FUtilityPreparedProfile& Profile)
{
	constexpr std::array<FUtilityBucket, 1> Buckets{{{1, 0.0}}};
	const std::vector<FUtilityValue> Samples(FLimits::MaxSamplesPerCurve + 1, 1.0F);
	std::array<FUtilityConsideration, FUtilityCandidate::MaxConsiderations> Considerations;
	std::vector<FUtilityCandidate> Candidates(FLimits::MaxCandidates);
	for (FUtilityIndex Index = 0; Index < Candidates.size(); ++Index)
	{
		Candidates[Index].Key.OptionId = static_cast<FUtilityOptionId>(Index + 1);
		Candidates[Index].Considerations = Considerations;
	}
	const FUtilityRequest OneCandidate{Buckets, std::span{Candidates}.first(1)};
	Considerations.front().CurveSamples = Samples;
	if (!IsRejectionWithoutAllocation(Profile, OneCandidate, EUtilityValidationReason::PreparedCurveSampleLimit))
	{
		return false;
	}
	const FUtilityRequest AllCandidates{Buckets, Candidates};
	constexpr FUtilityIndex TotalConsiderations = FLimits::MaxCandidates * FUtilityCandidate::MaxConsiderations;
	constexpr FUtilityIndex SamplesAtReferenceLimit = FLimits::MaxReferencedSamples / TotalConsiderations;
	for (FUtilityConsideration& Consideration : Considerations)
	{
		Consideration.CurveSamples = std::span{Samples}.first(SamplesAtReferenceLimit + 1);
	}
	if (!IsRejectionWithoutAllocation(Profile, AllCandidates, EUtilityValidationReason::PreparedCurveSampleLimit))
	{
		return false;
	}
	for (FUtilityConsideration& Consideration : Considerations)
	{
		Consideration.CurveSamples = std::span{Samples}.first(SamplesAtReferenceLimit);
	}
	return IsRejectionWithoutAllocation(Profile, AllCandidates, EUtilityValidationReason::PreparedByteLimit);
}

bool FUtilityPreparationTest::IsRejectionWithoutAllocation(FUtilityPreparedProfile& Profile,
	const FUtilityRequest& Request, EUtilityValidationReason Reason)
{
	const std::size_t Before = FAllocation::AllocationAttempts();
	const std::optional<FUtilityValidationFailure> Failure = Profile.Prepare(Request);
	return Failure && Failure->Reason == Reason && FAllocation::AllocationAttempts() == Before;
}

bool FUtilityPreparationTest::IsSelection(const FUtilityResult& Result, FUtilityOptionId OptionId, FUtilityScore Score)
{
	return Result.Status == EUtilityResultStatus::Selected && Result.Selection
		&& Result.Selection->Key.OptionId == OptionId && Result.Selection->AdjustedScore == Score;
}
}

int main()
{
	using FTest = Nexus::Utility::Tests::FUtilityPreparationTest;
	if (!FTest::CheckEmpty() || !FTest::CheckLimits() || !FTest::CheckRecovery())
	{
		std::fputs("Prepared profile capacity or recovery test failed\n", stderr);
		return 1;
	}
	return 0;
}
