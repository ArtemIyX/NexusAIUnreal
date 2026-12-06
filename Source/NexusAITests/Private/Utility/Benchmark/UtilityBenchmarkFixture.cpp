#include "UtilityBenchmarkFixture.h"

#include "Utility/UtilityEvaluator.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Utility::Tests
{
FUtilityBenchmarkFixture::FUtilityBenchmarkFixture(
	FUtilityIndex AgentCount, bool bUsesSampledCurves, bool bHasDiagnostics)
	: Candidates(AgentCount * CandidateCount)
	, Considerations(AgentCount * CandidateCount * ConsiderationCount)
	, Diagnostics(bHasDiagnostics ? AgentCount * CandidateCount : 0)
	, Requests(AgentCount)
{
	constexpr FUtilityIndex LastSample = CurveSampleCount - 1;
	for (FUtilityIndex Index = 0; Index < LastSample; ++Index)
	{
		const FUtilityValue X = static_cast<FUtilityValue>(Index) / static_cast<FUtilityValue>(LastSample);
		CurveSamples[Index] = X * X;
	}
	// Keep the endpoint valid even if the build replaces division with a rounded reciprocal.
	CurveSamples[LastSample] = 1.0F;

	for (FUtilityIndex Index = 0; Index < AgentCount; ++Index)
	{
		InitializeAgent(Index, bUsesSampledCurves, bHasDiagnostics);
	}
}

void FUtilityBenchmarkFixture::InitializeAgent(FUtilityIndex AgentIndex, bool bUsesSampledCurves, bool bHasDiagnostics)
{
	constexpr FUtilityTick ElapsedTicks = 20;
	constexpr FUtilityTick MinimumTicks = 10;
	constexpr FUtilityValue InertiaBonus = 0.15F;
	constexpr FUtilityValue SwitchMargin = 0.10F;

	for (FUtilityIndex Index = 0; Index < CandidateCount; ++Index)
	{
		InitializeCandidate(AgentIndex, Index, bUsesSampledCurves);
	}

	const FUtilityIndex First = AgentIndex * CandidateCount;
	const FUtilityCandidateKey CurrentKey = Candidates[First + AgentIndex % CandidateCount].Key;
	FUtilityRequest& Request = Requests[AgentIndex];
	Request.Buckets = Buckets;
	Request.Candidates = std::span<const FUtilityCandidate>(Candidates).subspan(First, CandidateCount);
	Request.Commitment = FUtilityCommitment{CurrentKey, ElapsedTicks, MinimumTicks, InertiaBonus, SwitchMargin};
	if (bHasDiagnostics)
	{
		Request.Diagnostics = std::span<FUtilityCandidateDiagnostic>(Diagnostics).subspan(First, CandidateCount);
	}
}

void FUtilityBenchmarkFixture::InitializeCandidate(
	FUtilityIndex AgentIndex, FUtilityIndex CandidateIndex, bool bUsesSampledCurves)
{
	constexpr FUtilityIndex IneligibleStride = 11;
	constexpr FUtilityIndex CooldownStride = 13;
	constexpr FUtilityIndex InputVariants = 23;
	constexpr FUtilityIndex CandidateInputStride = 3;
	constexpr FUtilityIndex ConsiderationInputStride = 5;

	const FUtilityIndex FlatCandidate = AgentIndex * CandidateCount + CandidateIndex;
	const FUtilityIndex FirstConsideration = FlatCandidate * ConsiderationCount;
	const FUtilityIndex Variety = AgentIndex + CandidateIndex;
	FUtilityCandidate& Candidate = Candidates[FlatCandidate];
	Candidate.Key.OptionId = static_cast<FUtilityOptionId>(CandidateIndex + 1);
	Candidate.BucketIndex = CandidateIndex % Buckets.size();
	Candidate.bIsEligible = Variety % IneligibleStride != 0;
	Candidate.bIsOnCooldown = Variety % CooldownStride == 0;
	Candidate.Considerations =
		std::span<const FUtilityConsideration>(Considerations).subspan(FirstConsideration, ConsiderationCount);

	for (FUtilityIndex Index = 0; Index < ConsiderationCount; ++Index)
	{
		const FUtilityIndex Phase =
			AgentIndex + CandidateIndex * CandidateInputStride + Index * ConsiderationInputStride;
		FUtilityConsideration& Consideration = Considerations[FirstConsideration + Index];
		Consideration.Value =
			static_cast<FUtilityValue>(Phase % InputVariants) / static_cast<FUtilityValue>(InputVariants - 1);
		if (bUsesSampledCurves)
		{
			Consideration.CurveSamples = CurveSamples;
		}
	}
}

FUtilityResult FUtilityBenchmarkFixture::EvaluateAgent(FUtilityIndex AgentIndex) const
{
	return FUtilityEvaluator::Evaluate(Requests[AgentIndex]);
}

FUtilityIndex FUtilityBenchmarkFixture::EvaluateBatch() const
{
	const FUtilityIndex PassCount = EvaluationsPerBatch / Requests.size();
	FUtilityIndex Checksum = 0;
	for (FUtilityIndex Pass = 0; Pass < PassCount; ++Pass)
	{
		for (const FUtilityRequest& Request : Requests)
		{
			const FUtilityResult Result = FUtilityEvaluator::Evaluate(Request);
			if (!Result.Selection)
			{
				return 0;
			}
			Checksum += Result.Selection->Key.OptionId;
		}
	}
	return Checksum;
}
}

#endif
