#include "UtilityTestAssertions.h"

#include "Utility/Data/Structs/UtilityBucket.h"
#include "Utility/Data/Structs/UtilityCandidateDiagnostic.h"
#include "Utility/UtilityEvaluator.h"

#include "Misc/AutomationTest.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Utility::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityRankingTest, "NexusAI.Utility.Ranking",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityRankingTest::RunTest(const FString&)
{
	constexpr FUtilityCandidateKey FirstSubject{1, 1};
	constexpr FUtilityCandidateKey SecondSubject{1, 2};
	constexpr FUtilityCandidateKey OtherOption{2};
	constexpr std::array<FUtilityBucket, 2> Buckets{{{9, 0.0}, {3, 0.0}}};
	std::array<FUtilityCandidate, 3> Candidates{
		FUtilityTestAssertions::MakeCandidate(FirstSubject, 0.25F),
		FUtilityTestAssertions::MakeCandidate(SecondSubject, 0.5F),
		FUtilityTestAssertions::MakeCandidate(OtherOption, 1.0F, 1),
	};
	std::array<FUtilityCandidateDiagnostic, Candidates.size()> Diagnostics;
	FUtilityRequest Request{.Buckets = Buckets, .Candidates = Candidates, .Diagnostics = Diagnostics};

	const FUtilityResult Initial = FUtilityEvaluator::Evaluate(Request);
	FUtilityTestAssertions::ExpectSelection(*this, Initial, SecondSubject);
	TestTrue(TEXT("The top qualified rank wins despite a higher score below it"),
		Initial.Selection && Initial.Selection->Rank == Buckets.front().Rank);

	Candidates.front().Weight = Candidates[1].Weight;
	FUtilityTestAssertions::ExpectSelection(*this, FUtilityEvaluator::Evaluate(Request), FirstSubject);

	Request.Commitment = FUtilityCommitment{.CurrentKey = SecondSubject, .InertiaBonus = 0.5F};
	FUtilityTestAssertions::ExpectSelection(*this, FUtilityEvaluator::Evaluate(Request), SecondSubject);
	TestTrue(TEXT("Inertia does not spill into another subject of the same option"),
		Diagnostics.front().Scores && Diagnostics.front().Scores->Adjusted == 0.5);
	TestTrue(TEXT("The incumbent's exact key receives inertia"),
		Diagnostics[1].Scores && Diagnostics[1].Scores->Adjusted == 0.75);
	return true;
}
}

#endif
