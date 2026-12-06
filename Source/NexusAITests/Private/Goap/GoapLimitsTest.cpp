#include "GoapTestAssertions.h"

#include <array>
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::GOAP::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FGoapLimitsTest, "NexusAI.GOAP.Limits", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGoapLimitsTest::RunTest(const FString&)
{

	constexpr FGoapFactMask Switch = 1;
	constexpr FGoapFactMask Goal = 2;
	constexpr FGoapFactMask Domain = Switch | Goal;
	constexpr std::uint32_t MaxActionCost = std::numeric_limits<std::uint32_t>::max();
	constexpr std::uint64_t Total = std::uint64_t{MaxActionCost} * 2;
	constexpr std::array<FGoapAction, 2> Actions{{
		{0, {0, Switch}, {Switch, 0}, MaxActionCost},
		{1, {Switch, 0}, {Goal, Switch}, MaxActionCost},
	}};
	FGoapWorkspace Empty{};
	FGoapWorkspace Workspace{4};
	FGoapRequest Request{Domain, 0, {}, Actions, {0, 1, 0}};
	const FGoapResult Satisfied = FGoapPlanner::Plan(Request, Empty, {});
	FGoapResult Expected{};
	Expected.Status = EGoapStatus::AlreadySatisfied;
	FGoapTestAssertions::ExpectSameResult(*this, Satisfied, Expected);
	Request.Goal = {Goal, 0};
	const FGoapResult ZeroDepth = FGoapPlanner::Plan(Request, Empty, {});
	Expected.Status = EGoapStatus::NoPlanWithinLimits;
	FGoapTestAssertions::ExpectSameResult(*this, ZeroDepth, Expected);

	Request.Limits = {2, 1, Total};
	Request.Actions = {};
	const FGoapResult NoActions = FGoapPlanner::Plan(Request, Workspace, {});
	Expected.Counters.AdmittedNodes = 1;
	Expected.Counters.ExpandedNodes = 1;
	FGoapTestAssertions::ExpectSameResult(*this, NoActions, Expected);

	Request.Actions = Actions;
	Request.Limits.NodeBudget = 3;
	constexpr FGoapActionId Sentinel = FGoapTestAssertions::Unwritten;
	std::array<FGoapActionId, 2> Output{Sentinel, Sentinel};
	constexpr std::array<FGoapActionId, 2> PlanIds{0, 1};
	const FGoapResult ExactLimits = FGoapPlanner::Plan(Request, Workspace, Output);
	FGoapTestAssertions::ExpectPlan(*this, ExactLimits, Total, Output, PlanIds);
	TestEqual(TEXT("Last permitted admission reaches goal"), ExactLimits.Counters.AdmittedNodes, std::size_t{3});

	Output.fill(Sentinel);
	Request.Limits.MaxCost = Total - 1;
	const FGoapResult CostPruned = FGoapPlanner::Plan(Request, Workspace, Output);
	FGoapTestAssertions::ExpectStatus(*this, CostPruned, EGoapStatus::NoPlanWithinLimits);
	TestEqual(TEXT("One successor exceeds cost ceiling"), CostPruned.Counters.CostPrunedTransitions, std::size_t{1});
	TestEqual(TEXT("Cost prune does not consume a node"), CostPruned.Counters.AdmittedNodes, std::size_t{2});
	Request.Limits.MaxCost = Total;
	Request.Limits.NodeBudget = 2;
	const FGoapResult NodeExceeded = FGoapPlanner::Plan(Request, Workspace, Output);
	FGoapTestAssertions::ExpectStatus(*this, NodeExceeded, EGoapStatus::NodeBudgetExceeded);
	TestEqual(TEXT("Excess node was never admitted"), NodeExceeded.Counters.AdmittedNodes, std::size_t{2});
	TestTrue(TEXT("Pruned and exhausted searches preserve output"), Output[0] == Sentinel && Output[1] == Sentinel);

	constexpr std::array<FGoapAction, 2> QueuedGoalActions{{
		{0, {}, {Goal, 0}, 1},
		{1, {}, {Switch, 0}, 1},
	}};
	Request.Actions = QueuedGoalActions;
	const FGoapResult GoalQueued = FGoapPlanner::Plan(Request, Workspace, Output);
	FGoapTestAssertions::ExpectStatus(*this, GoalQueued, EGoapStatus::NodeBudgetExceeded);
	TestTrue(
		TEXT("A queued goal is never published on budget failure"), Output[0] == Sentinel && Output[1] == Sentinel);

	constexpr std::array<FGoapAction, 2> Reversible{{
		{0, {0, Switch}, {Switch, 0}, 1},
		{1, {Switch, 0}, {0, Switch}, 1},
	}};
	Request.Actions = Reversible;
	Request.Limits = {3, 4, 3};
	const FGoapResult Impossible = FGoapPlanner::Plan(Request, Workspace, Output);
	FGoapTestAssertions::ExpectStatus(*this, Impossible, EGoapStatus::NoPlanWithinLimits);
	TestEqual(TEXT("Reversible actions revisit state at different depths"), Impossible.Counters.AdmittedNodes,
		std::size_t{4});
	TestEqual(TEXT("Depth-capped non-goal popped"), Impossible.Counters.DepthCappedNodes, std::size_t{1});
	TestEqual(TEXT("Depth cap prevents expansion"), Impossible.Counters.ExpandedNodes, std::size_t{3});
	return true;
}
}

#endif
