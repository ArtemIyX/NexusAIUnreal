#pragma once

#include "Goap/Data/Structs/GoapAction.h"
#include "Goap/GoapPlanner.h"

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::GOAP::Tests
{
class FGoapTestAssertions
{
public:
	static constexpr FGoapActionId Unwritten = 9999;

	static void ExpectStatus(FAutomationTestBase& Test, const FGoapResult& Result, EGoapStatus Status);
	static void ExpectSameResult(FAutomationTestBase& Test, const FGoapResult& First, const FGoapResult& Second);
	static void ExpectPlan(FAutomationTestBase& Test, const FGoapResult& Result, std::uint64_t Cost,
		std::span<const FGoapActionId> Actual, std::span<const FGoapActionId> Expected);
	[[nodiscard]] static bool Matches(FGoapFactMask State, const FGoapCondition& Condition);
	[[nodiscard]] static FGoapFactMask Apply(FGoapFactMask State, const FGoapEffect& Effect);
	static void ExpectReplay(FAutomationTestBase& Test, const FGoapRequest& Request, const FGoapResult& Result,
		std::span<const FGoapActionId> Output);
};
}

#endif
