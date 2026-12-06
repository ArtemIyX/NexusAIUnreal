#include "GoapTestAssertions.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::GOAP::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGoapFactSemanticsTest, "NexusAI.GOAP.FactSemantics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGoapFactSemanticsTest::RunTest(const FString&)
{

	constexpr FGoapFactMask Lock = 1;
	constexpr FGoapFactMask Ready = 2;
	constexpr FGoapFactMask Blocked = 4;
	constexpr FGoapFactMask High = FGoapFactMask{1} << 63;
	constexpr std::array<FGoapAction, 4> Actions{{
		{0, {Lock, 0}, {Lock, 0}, 1},
		{2, {Lock, 0}, {Ready, Lock | Blocked}, 2},
		{4, {Ready, Lock}, {High, 0}, 3},
		{8, {Lock, Blocked}, {High | Ready, Lock}, 1},
	}};
	const FGoapRequest Request{
		Lock | Ready | Blocked | High, Lock | Blocked, {Ready | High, Lock | Blocked}, Actions, {2, 3, 5}};
	FGoapWorkspace Workspace{3};
	std::array<FGoapActionId, 2> Output{};
	const FGoapResult Result = FGoapPlanner::Plan(Request, Workspace, Output);
	constexpr std::array<FGoapActionId, 2> Expected{2, 4};
	FGoapTestAssertions::ExpectPlan(*this, Result, 5, Output, Expected);
	FGoapTestAssertions::ExpectReplay(*this, Request, Result, Output);
	TestEqual(
		TEXT("Only state-changing applicable successors consume nodes"), Result.Counters.AdmittedNodes, std::size_t{3});
	TestEqual(TEXT("Root and Ready expanded"), Result.Counters.ExpandedNodes, std::size_t{2});
	TestEqual(TEXT("Exact-depth goal is checked before the cap"), Result.Counters.DepthCappedNodes, std::size_t{0});
	return true;
}
}

#endif
