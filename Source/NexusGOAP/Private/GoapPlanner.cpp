#include "Goap/GoapPlanner.h"

#include "GoapActionFilter.h"
#include "GoapActionGroups.h"
#include "GoapInsights.h"
#include "Data/Structs/GoapNode.h"

namespace Nexus::GOAP
{
FGoapResult FGoapPlanner::Plan(
	const FGoapRequest& Request, FGoapWorkspace& Workspace, const std::span<FGoapActionId> Output) noexcept
{
	NEXUSGOAP_CPU_SCOPE(NexusGOAP_Plan);
	bool bHasUniformCost = false;
	FGoapFactMask WrittenFacts = 0;
	FGoapResult Result = Validate(Request, bHasUniformCost, WrittenFacts);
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

	Workspace.Reset(WrittenFacts, Request.Limits.MaxDepth, bHasUniformCost);
	if (FGoapActionFilter::ShouldPrepare(Request))
	{
		SearchWide(Request, Workspace, Output, Result);
	}
	else if (FGoapActionGroups::ShouldPrepare(Request))
	{
		SearchWithActionGroups(Request, Workspace, Output, Result);
	}
	else
	{
		Search(Request, Workspace, Output, Result, nullptr);
	}
	return Result;
}

void FGoapPlanner::SearchWithActionGroups(const FGoapRequest& Request, FGoapWorkspace& Workspace,
	const std::span<FGoapActionId> Output, FGoapResult& Result) noexcept
{
	const FGoapActionGroups Groups{Request.Actions};
	if (Groups.IsWorthUsing())
	{
		SearchCoalesced(Request, Workspace, Output, Result, Groups);
	}
	else
	{
		SearchWithTransitionGroups(Request, Workspace, Output, Result);
	}
}

void FGoapPlanner::Publish(const FGoapWorkspace& Workspace, const std::size_t GoalIndex,
	const std::span<FGoapActionId> Output, FGoapResult& Result) noexcept
{
	NEXUSGOAP_CPU_SCOPE(NexusGOAP_Publish);
	const FGoapWorkspace::FNode& Goal = Workspace.Nodes[GoalIndex];
	const std::size_t Depth = Goal.GetDepth();
	Result.StepCount = Depth;
	Result.TotalCost = Goal.GetCost();
	Result.RequiredOutputCapacity = Depth;
	if (Output.size() < Depth)
	{
		Result.Status = EGoapStatus::OutputTooSmall;
		return;
	}

	std::size_t NodeIndex = GoalIndex;
	for (std::size_t Remaining = Depth; Remaining != 0; --Remaining)
	{
		const FGoapWorkspace::FNode& Node = Workspace.Nodes[NodeIndex];
		Output[Remaining - 1] = Node.ActionId;
		NodeIndex = Node.ParentIndex;
	}
	Result.Status = EGoapStatus::Found;
}
}
