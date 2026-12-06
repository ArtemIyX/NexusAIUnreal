#include "UtilityComparisonFixture.h"

#include "Misc/AutomationTest.h"

#include <cmath>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Utility::Tests
{
FUtilityComparisonFixture::FUtilityComparisonFixture(const FUtilityBenchmarkFixture& Reference)
	: Reference(Reference)
	, Candidates(Reference.GetRequests().size() * FUtilityBenchmarkFixture::CandidateCount)
	, Values(Candidates.size() * FUtilityBenchmarkFixture::ConsiderationCount)
	, Diagnostics(Reference.GetRequests().front().Diagnostics.empty() ? 0 : Candidates.size())
	, Inputs(Reference.GetRequests().size())
	, SimdResults(Inputs.size())
{
	PrepareFailure = Profile.Prepare(Reference.GetRequests().front());
	for (FUtilityIndex Index = 0; Index < Inputs.size(); ++Index)
	{
		InitializeAgent(Reference.GetRequests()[Index], Index);
	}
}

void FUtilityComparisonFixture::InitializeAgent(const FUtilityRequest& Request, FUtilityIndex AgentIndex)
{
	constexpr FUtilityIndex CandidateCount = FUtilityBenchmarkFixture::CandidateCount;
	constexpr FUtilityIndex ValueCount = CandidateCount * FUtilityBenchmarkFixture::ConsiderationCount;
	const FUtilityIndex CandidateStart = AgentIndex * CandidateCount;
	const FUtilityIndex ValueStart = AgentIndex * ValueCount;
	FUtilityIndex ValueIndex = ValueStart;
	for (FUtilityIndex CandidateIndex = 0; CandidateIndex < CandidateCount; ++CandidateIndex)
	{
		const FUtilityCandidate& Candidate = Request.Candidates[CandidateIndex];
		Candidates[CandidateStart + CandidateIndex] = {Candidate.bIsEligible, Candidate.bIsOnCooldown};
		for (const FUtilityConsideration& Consideration : Candidate.Considerations)
		{
			Values[ValueIndex++] = Consideration.Value;
		}
	}

	FUtilityPreparedInput& Input = Inputs[AgentIndex];
	Input.Candidates = std::span<const FUtilityCandidateState>(Candidates).subspan(CandidateStart, CandidateCount);
	Input.Values = std::span<const FUtilityValue>(Values).subspan(ValueStart, ValueCount);
	Input.Commitment = Request.Commitment;
	if (!Diagnostics.empty())
	{
		Input.Diagnostics = std::span<FUtilityCandidateDiagnostic>(Diagnostics).subspan(CandidateStart, CandidateCount);
	}
}

bool FUtilityComparisonFixture::CheckParity(FAutomationTestBase& Test) const
{
	if (!Test.TestFalse(TEXT("Benchmark profile prepares"), PrepareFailure.has_value()))
	{
		return false;
	}

	std::vector<FUtilityResult> Results(Inputs.size());
	if (!Test.TestTrue(TEXT("SIMD parity inputs are accepted"), Profile.EvaluateBatch(Inputs, Results)))
	{
		return false;
	}

	bool bMatches = true;
	for (FUtilityIndex Index = 0; Index < Inputs.size(); ++Index)
	{
		bMatches &= CompareAgent(Test, Index, Results[Index]);
	}
	return bMatches;
}

bool FUtilityComparisonFixture::CompareAgent(
	FAutomationTestBase& Test, FUtilityIndex AgentIndex, const FUtilityResult& SimdResult) const
{
	const FUtilityResult Expected = Reference.EvaluateAgent(AgentIndex);
	const FUtilityResult Scalar = Profile.Evaluate(Inputs[AgentIndex]);
	bool bMatches =
		Test.TestTrue(TEXT("Reference benchmark agent selects a candidate"), Expected.Selection.has_value());
	bMatches &= Test.TestTrue(FString::Printf(TEXT("Prepared scalar matches reference agent %llu"),
								  static_cast<unsigned long long>(AgentIndex)),
		Matches(Expected, Scalar));
	bMatches &= Test.TestTrue(FString::Printf(TEXT("Prepared SIMD matches reference agent %llu"),
								  static_cast<unsigned long long>(AgentIndex)),
		Matches(Expected, SimdResult));
	return bMatches;
}

bool FUtilityComparisonFixture::Matches(const FUtilityResult& Expected, const FUtilityResult& Actual)
{
	constexpr FUtilityScore ScoreTolerance = 1.0e-12;
	return Expected.Status == Actual.Status && Expected.Selection && Actual.Selection
		&& Expected.Selection->Key == Actual.Selection->Key && Expected.Selection->Rank == Actual.Selection->Rank
		&& Expected.Selection->Reason == Actual.Selection->Reason
		&& std::abs(Expected.Selection->AdjustedScore - Actual.Selection->AdjustedScore) <= ScoreTolerance;
}

FUtilityIndex FUtilityComparisonFixture::MeasureScalarBatch() const
{
	const FUtilityIndex PassCount = FUtilityBenchmarkFixture::EvaluationsPerBatch / Inputs.size();
	FUtilityIndex Checksum = 0;
	for (FUtilityIndex Pass = 0; Pass < PassCount; ++Pass)
	{
		for (const FUtilityPreparedInput& Input : Inputs)
		{
			const FUtilityResult Result = Profile.Evaluate(Input);
			if (!Result.Selection)
			{
				return 0;
			}
			Checksum += Result.Selection->Key.OptionId;
		}
	}
	return Checksum;
}

FUtilityIndex FUtilityComparisonFixture::MeasureSimdBatch()
{
	const FUtilityIndex PassCount = FUtilityBenchmarkFixture::EvaluationsPerBatch / Inputs.size();
	FUtilityIndex Checksum = 0;
	for (FUtilityIndex Pass = 0; Pass < PassCount; ++Pass)
	{
		if (!Profile.EvaluateBatch(Inputs, SimdResults))
		{
			return 0;
		}
		for (const FUtilityResult& Result : SimdResults)
		{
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
