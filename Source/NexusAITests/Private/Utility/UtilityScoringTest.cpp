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
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityScoringTest, "NexusAI.Utility.Scoring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityScoringTest::RunTest(const FString&)
{
	constexpr std::array<FUtilityBucket, 1> Buckets{{{1, 0.0}}};
	std::array<FUtilityCandidate, 1> Candidates{FUtilityTestAssertions::MakeCandidate({1})};
	std::array<FUtilityCandidateDiagnostic, 1> Diagnostics;
	FUtilityRequest Request{.Buckets = Buckets, .Candidates = Candidates, .Diagnostics = Diagnostics};

	FUtilityTestAssertions::ExpectScore(*this, FUtilityEvaluator::Evaluate(Request), 1.0);

	constexpr std::array<FUtilityValue, 3> Curve{0.25F, 0.5F, 1.0F};
	std::array<FUtilityConsideration, 1> Inputs{{{0.0F, 1.0F, 3.0F, Curve}}};
	Candidates.front().Considerations = Inputs;
	FUtilityTestAssertions::ExpectScore(*this, FUtilityEvaluator::Evaluate(Request), 0.25);
	Inputs.front().Value = 1.0F;
	FUtilityTestAssertions::ExpectScore(*this, FUtilityEvaluator::Evaluate(Request), 0.25);
	Inputs.front().Value = 2.5F;
	FUtilityTestAssertions::ExpectScore(*this, FUtilityEvaluator::Evaluate(Request), 0.75);
	Inputs.front().Value = 3.0F;
	FUtilityTestAssertions::ExpectScore(*this, FUtilityEvaluator::Evaluate(Request), 1.0);
	Inputs.front().Value = 8.0F;
	FUtilityTestAssertions::ExpectScore(*this, FUtilityEvaluator::Evaluate(Request), 1.0);

	constexpr FUtilityValue MaxFloat = std::numeric_limits<FUtilityValue>::max();
	Inputs.front() = {0.0F, -MaxFloat, MaxFloat};
	FUtilityTestAssertions::ExpectScore(*this, FUtilityEvaluator::Evaluate(Request), 0.5);

	constexpr std::array<FUtilityConsideration, 2> TwoInputs{{{0.5F}, {0.5F}}};
	Candidates.front().Considerations = TwoInputs;
	FUtilityTestAssertions::ExpectScore(*this, FUtilityEvaluator::Evaluate(Request), 0.34375);

	const FUtilityCandidateKey Key = Candidates.front().Key;
	Candidates.front().Considerations = {};
	Request.Commitment = FUtilityCommitment{.CurrentKey = Key, .InertiaBonus = 0.5F};
	FUtilityTestAssertions::ExpectScore(*this, FUtilityEvaluator::Evaluate(Request), 1.5);
	TestTrue(TEXT("Base score remains unadjusted by inertia"),
		Diagnostics.front().Scores && Diagnostics.front().Scores->Base == 1.0);

	Candidates.front().Weight = 0.0F;
	FUtilityTestAssertions::ExpectNoChoice(*this, FUtilityEvaluator::Evaluate(Request));
	Candidates.front().Weight = 1.0F;
	constexpr std::array<FUtilityValue, 2> VetoCurve{0.0F, 0.0F};
	Inputs.front() = {0.5F, 0.0F, 1.0F, VetoCurve};
	Candidates.front().Considerations = Inputs;
	FUtilityTestAssertions::ExpectNoChoice(*this, FUtilityEvaluator::Evaluate(Request));
	TestTrue(TEXT("A curve returning zero removes the candidate"),
		Diagnostics.front().Disposition == EUtilityCandidateDisposition::ZeroPreference);
	return true;
}
}

#endif
