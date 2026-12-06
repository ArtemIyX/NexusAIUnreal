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
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityEligibilityTest, "NexusAI.Utility.Eligibility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityEligibilityTest::RunTest(const FString&)
{
	constexpr FUtilityCandidateKey Preferred{1};
	constexpr FUtilityCandidateKey Idle{2};
	std::array<FUtilityBucket, 2> Buckets{{{9, 0.5}, {1, 0.0}}};
	std::array<FUtilityCandidate, 2> Candidates{
		FUtilityTestAssertions::MakeCandidate(Preferred),
		FUtilityTestAssertions::MakeCandidate(Idle, 0.125F, 1),
	};
	std::array<FUtilityCandidateDiagnostic, Candidates.size()> Diagnostics;
	FUtilityRequest Request{.Buckets = Buckets, .Candidates = Candidates, .Diagnostics = Diagnostics};

	Candidates.front().bIsEligible = false;
	FUtilityTestAssertions::ExpectSelection(*this, FUtilityEvaluator::Evaluate(Request), Idle);
	Candidates.front().bIsEligible = true;
	Candidates.front().bIsOnCooldown = true;
	FUtilityTestAssertions::ExpectSelection(*this, FUtilityEvaluator::Evaluate(Request), Idle);
	Candidates.front().bIsOnCooldown = false;

	std::array<FUtilityConsideration, 1> Inputs{{{std::numeric_limits<FUtilityValue>::quiet_NaN()}}};
	Candidates.front().Considerations = Inputs;
	FUtilityTestAssertions::ExpectSelection(*this, FUtilityEvaluator::Evaluate(Request), Idle);
	TestTrue(TEXT("NaN isolates the affected candidate"),
		Diagnostics.front().Disposition == EUtilityCandidateDisposition::NonFiniteInput);
	Inputs.front().Value = std::numeric_limits<FUtilityValue>::infinity();
	FUtilityTestAssertions::ExpectSelection(*this, FUtilityEvaluator::Evaluate(Request), Idle);
	TestTrue(TEXT("Infinity isolates the affected candidate"),
		Diagnostics.front().Disposition == EUtilityCandidateDisposition::NonFiniteInput);

	Inputs.front().Value = 0.25F;
	FUtilityTestAssertions::ExpectSelection(*this, FUtilityEvaluator::Evaluate(Request), Idle);
	Inputs.front().Value = 0.5F;
	FUtilityTestAssertions::ExpectSelection(*this, FUtilityEvaluator::Evaluate(Request), Preferred);

	Request.Diagnostics = {};
	Request.Candidates = std::span{Candidates}.subspan(1);
	FUtilityTestAssertions::ExpectSelection(*this, FUtilityEvaluator::Evaluate(Request), Idle);
	Request.Candidates = {};
	FUtilityTestAssertions::ExpectNoChoice(*this, FUtilityEvaluator::Evaluate(Request));

	Request.Candidates = Candidates;
	Candidates.front().bIsEligible = false;
	Candidates.back().bIsEligible = false;
	FUtilityTestAssertions::ExpectNoChoice(*this, FUtilityEvaluator::Evaluate(Request));

	Buckets.front().Threshold = 0.0;
	Candidates.front().bIsEligible = true;
	Candidates.back().bIsEligible = true;
	Candidates.front().Weight = 0.0F;
	Candidates.back().Weight = 0.0F;
	FUtilityTestAssertions::ExpectNoChoice(*this, FUtilityEvaluator::Evaluate(Request));
	return true;
}
}

#endif
