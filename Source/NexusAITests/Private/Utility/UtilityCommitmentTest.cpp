#include "UtilityTestAssertions.h"

#include "Utility/Data/Structs/UtilityBucket.h"
#include "Utility/UtilityEvaluator.h"

#include "Misc/AutomationTest.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Utility::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityCommitmentTest, "NexusAI.Utility.Commitment",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityCommitmentTest::RunTest(const FString&)
{
	constexpr FUtilityCandidateKey Incumbent{1, 1};
	constexpr FUtilityCandidateKey Challenger{1, 2};
	constexpr FUtilityTick MinimumTicks = 10;
	std::array<FUtilityBucket, 2> Buckets{{{9, 0.0}, {1, 0.0}}};
	std::array<FUtilityCandidate, 2> Candidates{
		FUtilityTestAssertions::MakeCandidate(Incumbent, 0.25F, 1),
		FUtilityTestAssertions::MakeCandidate(Challenger, 0.875F, 1),
	};
	FUtilityRequest Request{
		.Buckets = Buckets,
		.Candidates = Candidates,
		.Commitment = FUtilityCommitment{Incumbent, MinimumTicks - 1, MinimumTicks, 1.0F, 0.5F},
	};

	const FUtilityResult BeforeMinimum = FUtilityEvaluator::Evaluate(Request);
	FUtilityTestAssertions::ExpectSelection(*this, BeforeMinimum, Incumbent);
	FUtilityTestAssertions::ExpectReason(*this, BeforeMinimum, EUtilitySelectionReason::MinimumDuration);
	FUtilityTestAssertions::ExpectScore(*this, BeforeMinimum, 0.5);

	Request.Commitment->ElapsedTicks = MinimumTicks;
	FUtilityTestAssertions::ExpectSelection(*this, FUtilityEvaluator::Evaluate(Request), Challenger);
	Candidates.back().Weight = 0.75F;
	const FUtilityResult OnMargin = FUtilityEvaluator::Evaluate(Request);
	FUtilityTestAssertions::ExpectSelection(*this, OnMargin, Incumbent);
	FUtilityTestAssertions::ExpectReason(*this, OnMargin, EUtilitySelectionReason::SwitchMargin);

	Request.Commitment->ElapsedTicks = 0;
	Candidates.back().BucketIndex = 0;
	const FUtilityResult Preempted = FUtilityEvaluator::Evaluate(Request);
	FUtilityTestAssertions::ExpectSelection(*this, Preempted, Challenger);
	FUtilityTestAssertions::ExpectReason(*this, Preempted, EUtilitySelectionReason::HigherRank);

	Candidates.back().BucketIndex = 1;
	Candidates.front().bIsEligible = false;
	FUtilityTestAssertions::ExpectSelection(*this, FUtilityEvaluator::Evaluate(Request), Challenger);
	Candidates.front().bIsEligible = true;
	Buckets.back().Threshold = 0.625;
	FUtilityTestAssertions::ExpectSelection(*this, FUtilityEvaluator::Evaluate(Request), Challenger);
	Buckets.back().Threshold = 0.0;

	Request.Commitment->CurrentKey = {1, 3};
	FUtilityTestAssertions::ExpectSelection(*this, FUtilityEvaluator::Evaluate(Request), Challenger);
	Request.Commitment.reset();
	Candidates.front().Weight = 1.0F;
	Candidates.front().bIsOnCooldown = true;
	FUtilityTestAssertions::ExpectSelection(*this, FUtilityEvaluator::Evaluate(Request), Challenger);
	Candidates.front().bIsOnCooldown = false;
	FUtilityTestAssertions::ExpectSelection(*this, FUtilityEvaluator::Evaluate(Request), Incumbent);
	return true;
}
}

#endif
