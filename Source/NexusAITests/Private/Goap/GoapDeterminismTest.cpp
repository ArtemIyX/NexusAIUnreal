#include "GoapTestAssertions.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::GOAP::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGoapDeterminismTest, "NexusAI.GOAP.Determinism",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGoapDeterminismTest::RunTest(const FString&)
{

	constexpr FGoapFactMask Start = 1;
	constexpr FGoapFactMask Left = 2;
	constexpr FGoapFactMask Right = 4;
	constexpr FGoapFactMask Middle = 8;
	constexpr FGoapFactMask Goal = 16;
	constexpr FGoapFactMask Alternate = 32;
	constexpr std::array<FGoapAction, 7> Actions{{
		{1, {Start, 0}, {Left, Start}, 1},
		{2, {Start, 0}, {Right, Start}, 4},
		{3, {Left, 0}, {Middle, Left}, 1},
		{4, {Middle, 0}, {Goal, Middle}, 3},
		{5, {Right, 0}, {Goal, Right}, 1},
		{6, {Right, 0}, {Goal, Right}, 1},
		{7, {Right, 0}, {Goal | Alternate, Right}, 1},
	}};
	const FGoapRequest Request{Start | Left | Right | Middle | Goal | Alternate, Start, {Goal, 0}, Actions, {3, 7, 5}};
	FGoapRequest AlternateRequest = Request;
	AlternateRequest.Goal = {Goal | Alternate, 0};
	FGoapWorkspace Reused{7};
	FGoapWorkspace Fresh{7};
	std::array<FGoapActionId, 3> Baseline{};
	std::array<FGoapActionId, 3> Output{};
	constexpr std::array<FGoapActionId, 2> Expected{2, 5};
	constexpr std::array<FGoapActionId, 2> AlternateRoute{2, 7};
	const FGoapResult First = FGoapPlanner::Plan(Request, Fresh, Baseline);
	FGoapTestAssertions::ExpectPlan(*this, First, 5, Baseline, Expected);
	TestEqual(
		TEXT("Equal-cost same-key alternative does not consume budget"), First.Counters.AdmittedNodes, std::size_t{7});
	for (std::size_t Pass = 0; Pass < 4; ++Pass)
	{
		const FGoapResult AlternateResult = FGoapPlanner::Plan(AlternateRequest, Reused, Output);
		FGoapTestAssertions::ExpectPlan(*this, AlternateResult, 5, Output, AlternateRoute);
		const FGoapResult Next = FGoapPlanner::Plan(Request, Reused, Output);
		FGoapTestAssertions::ExpectSameResult(*this, First, Next);
		TestTrue(TEXT("Same output including untouched suffix"), Baseline == Output);
	}
	return true;
}
}

#endif
