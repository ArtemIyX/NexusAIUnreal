#include "GoapTestAssertions.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::GOAP::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGoapOutputAndWorkspaceTest, "NexusAI.GOAP.OutputAndWorkspace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGoapOutputAndWorkspaceTest::RunTest(const FString&)
{

	constexpr FGoapFactMask Key = 1;
	constexpr FGoapFactMask Open = 2;
	constexpr std::array<FGoapAction, 2> Actions{{
		{1, {0, Key}, {Key, 0}, 2},
		{2, {Key, 0}, {Open, Key}, 3},
	}};
	const FGoapRequest Request{Key | Open, 0, {Open, 0}, Actions, {2, 3, 5}};
	constexpr std::array<FGoapActionId, 4> Sentinels{91, 82, 73, 64};
	std::array<FGoapActionId, 4> Output = Sentinels;
	FGoapWorkspace Small{2};
	const FGoapResult WorkspaceFailure = FGoapPlanner::Plan(Request, Small, Output);
	FGoapTestAssertions::ExpectStatus(*this, WorkspaceFailure, EGoapStatus::WorkspaceTooSmall);
	TestEqual(
		TEXT("No admissions before workspace validation"), WorkspaceFailure.Counters.AdmittedNodes, std::size_t{0});
	TestTrue(TEXT("Workspace failure preserves whole output"), Output == Sentinels);

	FGoapWorkspace Workspace{3};
	const FGoapResult OutputFailure = FGoapPlanner::Plan(Request, Workspace, std::span<FGoapActionId>{Output}.first(1));
	FGoapTestAssertions::ExpectStatus(*this, OutputFailure, EGoapStatus::OutputTooSmall);
	TestEqual(TEXT("Known plan cost"), OutputFailure.TotalCost, std::uint64_t{5});
	TestEqual(TEXT("Known plan length"), OutputFailure.StepCount, std::size_t{2});
	TestEqual(TEXT("Exact required capacity"), OutputFailure.RequiredOutputCapacity, std::size_t{2});
	TestTrue(TEXT("Output failure preserves whole output"), Output == Sentinels);

	constexpr std::array<FGoapActionId, 2> Expected{1, 2};
	const FGoapResult Retry = FGoapPlanner::Plan(Request, Workspace, Output);
	FGoapTestAssertions::ExpectPlan(*this, Retry, 5, Output, Expected);
	TestEqual(TEXT("Same admissions across retry"), Retry.Counters.AdmittedNodes, OutputFailure.Counters.AdmittedNodes);
	TestEqual(TEXT("Same expansions across retry"), Retry.Counters.ExpandedNodes, OutputFailure.Counters.ExpandedNodes);
	TestTrue(TEXT("Successful publication preserves suffix"), Output[2] == Sentinels[2] && Output[3] == Sentinels[3]);
	const FGoapResult FailedAgain = FGoapPlanner::Plan(Request, Workspace, {});
	FGoapTestAssertions::ExpectSameResult(*this, FailedAgain, OutputFailure);
	return true;
}
}

#endif
