#include "GoapTestAssertions.h"

#include <algorithm>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::GOAP::Tests
{
void FGoapTestAssertions::ExpectStatus(FAutomationTestBase& Test, const FGoapResult& Result, const EGoapStatus Status)
{
	Test.TestEqual(TEXT("Status"), static_cast<int>(Result.Status), static_cast<int>(Status));
}

void FGoapTestAssertions::ExpectSameResult(
	FAutomationTestBase& Test, const FGoapResult& First, const FGoapResult& Second)
{
	ExpectStatus(Test, First, Second.Status);
	Test.TestEqual(TEXT("Step count"), First.StepCount, Second.StepCount);
	Test.TestEqual(TEXT("Cost"), First.TotalCost, Second.TotalCost);
	Test.TestEqual(TEXT("Required capacity"), First.RequiredOutputCapacity, Second.RequiredOutputCapacity);
	Test.TestEqual(TEXT("Admitted"), First.Counters.AdmittedNodes, Second.Counters.AdmittedNodes);
	Test.TestEqual(TEXT("Expanded"), First.Counters.ExpandedNodes, Second.Counters.ExpandedNodes);
	Test.TestEqual(TEXT("Stale popped"), First.Counters.StaleNodesPopped, Second.Counters.StaleNodesPopped);
	Test.TestEqual(TEXT("Cost pruned"), First.Counters.CostPrunedTransitions, Second.Counters.CostPrunedTransitions);
	Test.TestEqual(TEXT("Depth capped"), First.Counters.DepthCappedNodes, Second.Counters.DepthCappedNodes);
}

void FGoapTestAssertions::ExpectPlan(FAutomationTestBase& Test, const FGoapResult& Result, const std::uint64_t Cost,
	const std::span<const FGoapActionId> Actual, const std::span<const FGoapActionId> Expected)
{
	ExpectStatus(Test, Result, EGoapStatus::Found);
	Test.TestEqual(TEXT("Step count"), Result.StepCount, Expected.size());
	Test.TestEqual(TEXT("Cost"), Result.TotalCost, Cost);
	if (Test.TestTrue(TEXT("Buffer has space for the expected plan"), Actual.size() >= Expected.size()))
	{
		Test.TestTrue(
			TEXT("Action IDs in execution order"), std::ranges::equal(Actual.first(Expected.size()), Expected));
	}
}

bool FGoapTestAssertions::Matches(const FGoapFactMask State, const FGoapCondition& Condition)
{
	for (FGoapFactMask Fact = 1; Fact != 0; Fact <<= 1)
	{
		const bool bIsTrue = (State & Fact) != 0;
		if (((Condition.RequiredTrue & Fact) != 0 && !bIsTrue) || ((Condition.RequiredFalse & Fact) != 0 && bIsTrue))
		{
			return false;
		}
	}
	return true;
}

FGoapFactMask FGoapTestAssertions::Apply(FGoapFactMask State, const FGoapEffect& Effect)
{
	for (FGoapFactMask Fact = 1; Fact != 0; Fact <<= 1)
	{
		if ((Effect.SetMask & Fact) != 0)
		{
			State |= Fact;
		}
		else if ((Effect.ClearMask & Fact) != 0 && (State & Fact) != 0)
		{
			State ^= Fact;
		}
	}
	return State;
}

void FGoapTestAssertions::ExpectReplay(FAutomationTestBase& Test, const FGoapRequest& Request,
	const FGoapResult& Result, const std::span<const FGoapActionId> Output)
{
	if (!Test.TestTrue(TEXT("Plan depth within bounds"),
			Result.StepCount <= Output.size() && Result.StepCount <= Request.Limits.MaxDepth))
	{
		return;
	}
	FGoapFactMask State = Request.InitialState;
	std::uint64_t Cost = 0;
	for (const FGoapActionId Id : Output.first(Result.StepCount))
	{
		const std::span<const FGoapAction>::iterator Action = std::ranges::find(Request.Actions, Id, &FGoapAction::Id);
		if (!Test.TestTrue(TEXT("Emitted action exists"), Action != Request.Actions.end()))
		{
			return;
		}
		Test.TestTrue(TEXT("Preconditions hold when replayed"), Matches(State, Action->Precondition));
		const FGoapFactMask Next = Apply(State, Action->Effect);
		Test.TestNotEqual(TEXT("Action changes state"), Next, State);
		State = Next;
		Cost += Action->Cost;
	}
	Test.TestTrue(TEXT("Goal holds after replay"), Matches(State, Request.Goal));
	Test.TestEqual(TEXT("Replayed cost"), Cost, Result.TotalCost);
	Test.TestTrue(TEXT("Replayed cost within bounds"), Cost <= Request.Limits.MaxCost);
}
}

#endif
