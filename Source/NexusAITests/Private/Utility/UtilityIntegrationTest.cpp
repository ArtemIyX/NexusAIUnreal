#include "UtilityTestAssertions.h"

#include "Utility/Data/Structs/UtilityBucket.h"
#include "Utility/Data/Structs/UtilityConsideration.h"
#include "Utility/UtilityEvaluator.h"

#include "Misc/AutomationTest.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Utility::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityIntegrationTest, "NexusAI.Utility.Integration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityIntegrationTest::RunTest(const FString&)
{
	constexpr std::array<FUtilityBucket, 2> NeedsAndLeisure{{{2, 0.20}, {1, 0.20}}};
	constexpr std::array<FUtilityConsideration, 1> Eat{{{0.70F}}};
	constexpr std::array<FUtilityConsideration, 1> Rest{{{0.75F}}};
	constexpr std::array<FUtilityConsideration, 1> Explore{{{0.95F}}};
	constexpr std::array<FUtilityOptionId, 3> ActionIds{10, 11, 12};
	constexpr std::array<FUtilityOptionId, 3> GoalIds{101, 102, 103};
	constexpr std::array Domains{ActionIds, GoalIds};

	for (const std::array<FUtilityOptionId, 3>& DomainIds : Domains)
	{
		std::array<FUtilityCandidate, 3> Candidates{
			FUtilityTestAssertions::MakeCandidate({DomainIds[0]}),
			FUtilityTestAssertions::MakeCandidate({DomainIds[1]}),
			FUtilityTestAssertions::MakeCandidate({DomainIds[2]}, 1.0F, 1),
		};
		Candidates[0].Considerations = Eat;
		Candidates[1].Considerations = Rest;
		Candidates[2].Considerations = Explore;
		FUtilityRequest Request{.Buckets = NeedsAndLeisure, .Candidates = Candidates};

		FUtilityTestAssertions::ExpectSelection(*this, FUtilityEvaluator::Evaluate(Request), Candidates[1].Key);
		Request.Commitment = FUtilityCommitment{.CurrentKey = Candidates[0].Key, .SwitchMargin = 0.1F};
		const FUtilityResult Held = FUtilityEvaluator::Evaluate(Request);
		FUtilityTestAssertions::ExpectSelection(*this, Held, Candidates[0].Key);
		FUtilityTestAssertions::ExpectReason(*this, Held, EUtilitySelectionReason::SwitchMargin);

		Candidates[0].bIsEligible = false;
		FUtilityTestAssertions::ExpectSelection(*this, FUtilityEvaluator::Evaluate(Request), Candidates[1].Key);
	}
	return true;
}
}

#endif
