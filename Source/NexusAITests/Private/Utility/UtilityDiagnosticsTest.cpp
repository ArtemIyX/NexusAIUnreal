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
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityDiagnosticsTest, "NexusAI.Utility.Diagnostics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityDiagnosticsTest::RunTest(const FString&)
{
	constexpr std::array<FUtilityBucket, 1> Buckets{{{3, 0.5}}};
	constexpr std::array<FUtilityConsideration, 1> NonFinite{{{std::numeric_limits<FUtilityValue>::quiet_NaN()}}};
	std::array<FUtilityCandidate, 7> Candidates{
		FUtilityTestAssertions::MakeCandidate({1}),
		FUtilityTestAssertions::MakeCandidate({2}),
		FUtilityTestAssertions::MakeCandidate({3}),
		FUtilityTestAssertions::MakeCandidate({4}, 0.0F),
		FUtilityTestAssertions::MakeCandidate({5}, 0.25F),
		FUtilityTestAssertions::MakeCandidate({6}, 0.75F),
		FUtilityTestAssertions::MakeCandidate({7}),
	};
	Candidates[0].bIsEligible = false;
	Candidates[0].bIsOnCooldown = true;
	Candidates[1].bIsOnCooldown = true;
	Candidates[1].Considerations = NonFinite;
	Candidates[2].Considerations = NonFinite;

	constexpr std::array ExpectedDispositions{
		EUtilityCandidateDisposition::Ineligible,
		EUtilityCandidateDisposition::OnCooldown,
		EUtilityCandidateDisposition::NonFiniteInput,
		EUtilityCandidateDisposition::ZeroPreference,
		EUtilityCandidateDisposition::BelowThreshold,
		EUtilityCandidateDisposition::Qualified,
		EUtilityCandidateDisposition::Qualified,
	};
	std::array<FUtilityCandidateDiagnostic, Candidates.size()> Diagnostics;
	FUtilityRequest Request{.Buckets = Buckets, .Candidates = Candidates, .Diagnostics = Diagnostics};
	const FUtilityResult First = FUtilityEvaluator::Evaluate(Request);
	FUtilityTestAssertions::ExpectSelection(*this, First, Candidates.back().Key);
	for (FUtilityIndex Index = 0; Index < Diagnostics.size(); ++Index)
	{
		const FUtilityCandidateDiagnostic& Diagnostic = Diagnostics[Index];
		const EUtilityCandidateDisposition Expected = ExpectedDispositions[Index];
		TestTrue(TEXT("Diagnostics follow input key order"), Diagnostic.Key == Candidates[Index].Key);
		TestTrue(TEXT("Diagnostics report the exact disposition"), Diagnostic.Disposition == Expected);
		const bool bHasScore = Expected == EUtilityCandidateDisposition::ZeroPreference
							|| Expected == EUtilityCandidateDisposition::BelowThreshold
							|| Expected == EUtilityCandidateDisposition::Qualified;
		TestTrue(TEXT("Only scored candidates have diagnostic scores"), Diagnostic.Scores.has_value() == bHasScore);
	}

	TestTrue(TEXT("Qualified losers retain exact base and adjusted scores"),
		Diagnostics[5].Scores && Diagnostics[5].Scores->Base == 0.75 && Diagnostics[5].Scores->Adjusted == 0.75);
	TestTrue(TEXT("A zero preference has two explicit zero scores"),
		Diagnostics[3].Scores && Diagnostics[3].Scores->Base == 0.0 && Diagnostics[3].Scores->Adjusted == 0.0);

	const std::array<FUtilityCandidateDiagnostic, Candidates.size()> Original = Diagnostics;
	const FUtilityRequest Unrelated{.Buckets = Buckets};
	FUtilityTestAssertions::ExpectNoChoice(*this, FUtilityEvaluator::Evaluate(Unrelated));
	const FUtilityResult Repeated = FUtilityEvaluator::Evaluate(Request);
	for (FUtilityIndex Index = 0; Index < Diagnostics.size(); ++Index)
	{
		const FUtilityCandidateDiagnostic& Before = Original[Index];
		const FUtilityCandidateDiagnostic& After = Diagnostics[Index];
		TestTrue(TEXT("Replay preserves keys and dispositions"),
			Before.Key == After.Key && Before.Disposition == After.Disposition);
		TestTrue(TEXT("Replay preserves score availability"), Before.Scores.has_value() == After.Scores.has_value());
		if (Before.Scores && After.Scores)
		{
			TestTrue(TEXT("Replay preserves exact scores"),
				Before.Scores->Base == After.Scores->Base && Before.Scores->Adjusted == After.Scores->Adjusted);
		}
	}

	Request.Diagnostics = {};
	const FUtilityResult Untraced = FUtilityEvaluator::Evaluate(Request);
	FUtilityTestAssertions::ExpectSameResult(*this, First, Repeated);
	FUtilityTestAssertions::ExpectSameResult(*this, First, Untraced);
	return true;
}
}

#endif
