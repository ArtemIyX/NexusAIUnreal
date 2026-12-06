#include "Utility/Data/Structs/UtilityCandidateState.h"
#include "Utility/Prepared/UtilityPreparedProfile.h"
#include "Utility/Data/Structs/UtilityBucket.h"
#include "Utility/Data/Structs/UtilityCandidate.h"
#include "Utility/Data/Structs/UtilityConsideration.h"
#include "Utility/UtilityEvaluator.h"

#include "Misc/AutomationTest.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Utility::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityPreparedParityTest, "NexusAI.Utility.PreparedParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityPreparedParityTest::RunTest(const FString&)
{
	constexpr FUtilityScore Threshold = 5.0 / 7.0;
	constexpr std::array<FUtilityBucket, 2> Buckets{{{2, Threshold}, {1, 0.0}}};
	constexpr std::array<FUtilityConsideration, 1> Considerations{{{5.0F, 0.0F, 7.0F}}};
	const std::array<FUtilityCandidate, 2> Candidates{{
		{.Key = {1}, .BucketIndex = 0, .bIsEligible = true, .Considerations = Considerations},
		{.Key = {2}, .BucketIndex = 1, .bIsEligible = true},
	}};
	const FUtilityRequest Request{.Buckets = Buckets, .Candidates = Candidates};
	FUtilityPreparedProfile Profile;
	if (!TestFalse(TEXT("Boundary profile prepares"), Profile.Prepare(Request).has_value()))
	{
		return false;
	}

	const FUtilityResult Reference = FUtilityEvaluator::Evaluate(Request);
	if (!TestTrue(TEXT("Reference includes the exact positive threshold"),
			Reference.Selection && Reference.Selection->Key.OptionId == 1))
	{
		return false;
	}

	constexpr std::array<FUtilityCandidateState, 2> States{{{true, false}, {true, false}}};
	constexpr std::array<FUtilityValue, 1> Values{5.0F};
	const FUtilityPreparedInput Input{.Candidates = States, .Values = Values};
	const FUtilityResult Scalar = Profile.Evaluate(Input);
	TestTrue(TEXT("Scalar selects the reference candidate at the exact threshold"),
		Scalar.Selection && Scalar.Selection->Key == Reference.Selection->Key);

	constexpr FUtilityIndex AgentCount = 5;
	std::array<FUtilityPreparedInput, AgentCount> Inputs;
	Inputs.fill(Input);
	std::array<FUtilityResult, AgentCount> Simd;
	if (!TestTrue(TEXT("SIMD accepts a full group and a scalar tail"), Profile.EvaluateBatch(Inputs, Simd)))
	{
		return false;
	}

	for (const FUtilityResult& Result : Simd)
	{
		TestTrue(TEXT("SIMD and its tail select the reference candidate at the exact threshold"),
			Result.Selection && Result.Selection->Key == Reference.Selection->Key);
	}
	return true;
}
}

#endif
