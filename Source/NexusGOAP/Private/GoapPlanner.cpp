#include "Goap/GoapPlanner.h"

#include "Goap/GoapAction.h"
#include "GoapNode.h"

FGoapResult FGoapPlanner::Plan(
	const FGoapRequest& Request, FGoapWorkspace& Workspace, const std::span<FGoapActionId> Output) noexcept
{
	FGoapResult Result = Validate(Request);
	if (Result.Status == EGoapStatus::InvalidRequest)
	{
		return Result;
	}
	if (Matches(Request.InitialState, Request.Goal))
	{
		Result.Status = EGoapStatus::AlreadySatisfied;
		return Result;
	}
	if (Request.Limits.MaxDepth == 0)
	{
		return Result;
	}
	if (Workspace.Nodes.size() < Request.Limits.NodeBudget)
	{
		Result.Status = EGoapStatus::WorkspaceTooSmall;
		return Result;
	}

	Workspace.Reset();
	Workspace.Admit({Request.InitialState}, Workspace.FindVisitedSlot(Request.InitialState, 0));
	while (Workspace.OpenCount != 0)
	{
		const std::size_t NodeIndex = Workspace.PopOpen();
		const FGoapWorkspace::FNode& Node = Workspace.Nodes[NodeIndex];
		if (Workspace.Visited[Workspace.FindVisitedSlot(Node.State, Node.Depth)] != NodeIndex)
		{
			++Result.Counters.StaleNodesPopped;
			continue;
		}
		if (Matches(Node.State, Request.Goal))
		{
			Publish(Workspace, NodeIndex, Output, Result);
			break;
		}
		if (Node.Depth == Request.Limits.MaxDepth)
		{
			++Result.Counters.DepthCappedNodes;
			continue;
		}
		if (!Expand(Request, Workspace, NodeIndex, Result.Counters))
		{
			Result.Status = EGoapStatus::NodeBudgetExceeded;
			break;
		}
	}
	Result.Counters.AdmittedNodes = Workspace.NodeCount;
	return Result;
}

bool FGoapPlanner::Matches(const FGoapFactMask State, const FGoapCondition& Condition) noexcept
{
	return (State & Condition.RequiredTrue) == Condition.RequiredTrue && (State & Condition.RequiredFalse) == 0;
}

bool FGoapPlanner::Expand(const FGoapRequest& Request, FGoapWorkspace& Workspace, const std::size_t NodeIndex,
	FGoapCounters& Counters) noexcept
{
	++Counters.ExpandedNodes;
	const FGoapWorkspace::FNode& Node = Workspace.Nodes[NodeIndex];
	const std::size_t NextDepth = Node.Depth + 1;
	for (const FGoapAction& Action : Request.Actions)
	{
		if (!Matches(Node.State, Action.Precondition))
		{
			continue;
		}
		const FGoapFactMask NextState = (Node.State & ~Action.Effect.ClearMask) | Action.Effect.SetMask;
		if (NextState == Node.State)
		{
			continue;
		}
		if (Action.Cost > Request.Limits.MaxCost - Node.Cost)
		{
			++Counters.CostPrunedTransitions;
			continue;
		}

		const FGoapPlanCost NextCost = Node.Cost + Action.Cost;
		const std::size_t Slot = Workspace.FindVisitedSlot(NextState, NextDepth);
		const std::size_t Best = Workspace.Visited[Slot];
		if (Best != FGoapWorkspace::NoNode && Workspace.Nodes[Best].Cost <= NextCost)
		{
			continue;
		}
		if (Workspace.NodeCount == Request.Limits.NodeBudget)
		{
			return false;
		}
		Workspace.Admit({NextState, NextCost, NextDepth, NodeIndex, Action.Id}, Slot);
	}
	return true;
}

void FGoapPlanner::Publish(const FGoapWorkspace& Workspace, const std::size_t GoalIndex,
	const std::span<FGoapActionId> Output, FGoapResult& Result) noexcept
{
	const FGoapWorkspace::FNode& Goal = Workspace.Nodes[GoalIndex];
	Result.StepCount = Goal.Depth;
	Result.TotalCost = Goal.Cost;
	Result.RequiredOutputCapacity = Goal.Depth;
	if (Output.size() < Goal.Depth)
	{
		Result.Status = EGoapStatus::OutputTooSmall;
		return;
	}

	std::size_t NodeIndex = GoalIndex;
	for (std::size_t Remaining = Goal.Depth; Remaining != 0; --Remaining)
	{
		const FGoapWorkspace::FNode& Node = Workspace.Nodes[NodeIndex];
		Output[Remaining - 1] = Node.ActionId;
		NodeIndex = Node.ParentIndex;
	}
	Result.Status = EGoapStatus::Found;
}
