#include "GoapTestAssertions.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::GOAP::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGoapOptimalityTest, "NexusAI.GOAP.Optimality",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGoapOptimalityTest::RunTest(const FString&)
{

	constexpr FGoapFactMask Start = 1;
	constexpr FGoapFactMask Left = 2;
	constexpr FGoapFactMask Right = 4;
	constexpr FGoapFactMask Hub = 8;
	constexpr FGoapFactMask Goal = 16;
	constexpr std::array<FGoapAction, 6> Actions{{
		{1, {Start, 0}, {Left, Start}, 1},
		{2, {Start, 0}, {Right, Start}, 2},
		{3, {Left, 0}, {Hub, Left}, 8},
		{4, {Right, 0}, {Hub, Right}, 1},
		{5, {Hub, 0}, {Goal, Hub}, 10},
		{6, {Start, 0}, {Goal, Start}, 20},
	}};
	const FGoapRequest Request{Start | Left | Right | Hub | Goal, Start, {Goal, 0}, Actions, {3, 7, 20}};
	FGoapWorkspace Workspace{7};
	std::array<FGoapActionId, 3> Output{};
	const FGoapResult Result = FGoapPlanner::Plan(Request, Workspace, Output);
	constexpr std::array<FGoapActionId, 3> Expected{2, 4, 5};
	FGoapTestAssertions::ExpectPlan(*this, Result, 13, Output, Expected);
	TestEqual(TEXT("Cheaper replacement consumes another node"), Result.Counters.AdmittedNodes, std::size_t{7});
	TestEqual(TEXT("Superseded record skipped"), Result.Counters.StaleNodesPopped, std::size_t{1});
	TestEqual(TEXT("Stale record did not expand"), Result.Counters.ExpandedNodes, std::size_t{4});

	constexpr std::array<FGoapAction, 4> DepthActions{{
		{1, {Start, 0}, {Left, Start}, 1},
		{2, {Left, 0}, {Hub, Left}, 1},
		{3, {Start, 0}, {Hub, Start}, 5},
		{4, {Hub, 0}, {Goal, Hub}, 1},
	}};
	const FGoapRequest DepthRequest{Start | Left | Hub | Goal, Start, {Goal, 0}, DepthActions, {2, 5, 6}};
	const FGoapResult DepthResult = FGoapPlanner::Plan(DepthRequest, Workspace, Output);
	constexpr std::array<FGoapActionId, 2> ShortRoute{3, 4};
	FGoapTestAssertions::ExpectPlan(*this, DepthResult, 6, Output, ShortRoute);
	TestEqual(TEXT("Cheaper route reaches hub at depth cap"), DepthResult.Counters.DepthCappedNodes, std::size_t{1});
	return true;
}
}

#endif
