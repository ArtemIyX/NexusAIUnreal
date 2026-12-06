#include "GoapTestAssertions.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::GOAP::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGoapIntegrationTest, "NexusAI.GOAP.Integration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGoapIntegrationTest::RunTest(const FString&)
{

	constexpr FGoapFactMask HasLoot = 1;
	constexpr FGoapFactMask HasMoney = 2;
	constexpr FGoapFactMask HasFood = 4;
	constexpr FGoapFactMask Fed = 8;
	constexpr FGoapActionId SellLoot = 40;
	constexpr FGoapActionId BuyFood = 12;
	constexpr FGoapActionId Eat = 25;
	constexpr std::array<FGoapAction, 3> Actions{{
		{BuyFood, {HasMoney, 0}, {HasFood, HasMoney}, 3},
		{Eat, {HasFood, 0}, {Fed, HasFood}, 1},
		{SellLoot, {HasLoot, 0}, {HasMoney, HasLoot}, 2},
	}};
	const FGoapRequest Request{HasLoot | HasMoney | HasFood | Fed, HasLoot, {Fed, 0}, Actions, {3, 4, 6}};
	FGoapWorkspace Workspace{4};
	std::array<FGoapActionId, 3> Output{};
	const FGoapResult Result = FGoapPlanner::Plan(Request, Workspace, Output);
	constexpr std::array<FGoapActionId, 3> Expected{SellLoot, BuyFood, Eat};
	FGoapTestAssertions::ExpectPlan(*this, Result, 6, Output, Expected);
	FGoapTestAssertions::ExpectReplay(*this, Request, Result, Output);
	return true;
}
}

#endif
