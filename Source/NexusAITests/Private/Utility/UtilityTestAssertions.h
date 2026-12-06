#pragma once

#include "Utility/Data/Structs/UtilityCandidate.h"
#include "Utility/Data/Structs/UtilityResult.h"

class FAutomationTestBase;

namespace Nexus::Utility
{
struct FUtilityRequest;
}

namespace Nexus::Utility::Tests
{
class FUtilityTestAssertions
{
public:
	[[nodiscard]] static FUtilityCandidate MakeCandidate(
		const FUtilityCandidateKey& Key, FUtilityValue Weight = 1.0F, FUtilityIndex BucketIndex = 0);
	static void ExpectSelection(
		FAutomationTestBase& Test, const FUtilityResult& Result, const FUtilityCandidateKey& Key);
	static void ExpectNoChoice(FAutomationTestBase& Test, const FUtilityResult& Result);
	static void ExpectScore(FAutomationTestBase& Test, const FUtilityResult& Result, FUtilityScore AdjustedScore);
	static void ExpectReason(FAutomationTestBase& Test, const FUtilityResult& Result, EUtilitySelectionReason Reason);
	static void ExpectValidation(
		FAutomationTestBase& Test, const FUtilityRequest& Request, const FUtilityValidationFailure& Expected);
	static void ExpectSameResult(FAutomationTestBase& Test, const FUtilityResult& First, const FUtilityResult& Second);
};
}
