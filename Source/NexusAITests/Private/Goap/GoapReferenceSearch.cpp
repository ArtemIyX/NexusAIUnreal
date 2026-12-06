#include "GoapReferenceSearch.h"

#include "GoapTestAssertions.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::GOAP::Tests
{
FGoapReferenceSearch::FGoapReferenceSearch(const FGoapRequest& InRequest, const std::span<FGoapActionId> InOutput)
	: Request(InRequest)
	, Output(InOutput)
{
	Nodes.reserve(Request.Limits.NodeBudget);
}

FGoapResult FGoapReferenceSearch::Plan(const FGoapRequest& Request, const std::span<FGoapActionId> Output)
{
	FGoapReferenceSearch Search{Request, Output};
	return Search.Run();
}

FGoapResult FGoapReferenceSearch::Run()
{
	if (FGoapTestAssertions::Matches(Request.InitialState, Request.Goal))
	{
		Result.Status = EGoapStatus::AlreadySatisfied;
		return Result;
	}
	if (Request.Limits.MaxDepth == 0)
	{
		return Result;
	}
	Admit({Request.InitialState});
	while (!Open.empty())
	{
		const std::size_t Index = std::get<2>(*Open.begin());
		Open.erase(Open.begin());
		const FGoapReferenceNode& Node = Nodes[Index];
		if (Best.at({Node.State, Node.Depth}) != Index)
		{
			++Result.Counters.StaleNodesPopped;
			continue;
		}
		if (FGoapTestAssertions::Matches(Node.State, Request.Goal))
		{
			Publish(Index);
			break;
		}
		if (Node.Depth == Request.Limits.MaxDepth)
		{
			++Result.Counters.DepthCappedNodes;
			continue;
		}
		if (!Expand(Index))
		{
			Result.Status = EGoapStatus::NodeBudgetExceeded;
			break;
		}
	}
	Result.Counters.AdmittedNodes = Nodes.size();
	return Result;
}

void FGoapReferenceSearch::Admit(const FGoapReferenceNode& Node)
{
	const std::size_t Index = Nodes.size();
	Nodes.push_back(Node);
	Best.insert_or_assign({Node.State, Node.Depth}, Index);
	Open.emplace(Node.Cost, Node.Depth, Index);
}

bool FGoapReferenceSearch::Expand(const std::size_t Index)
{
	++Result.Counters.ExpandedNodes;
	const FGoapReferenceNode Current = Nodes[Index];
	for (const FGoapAction& Action : Request.Actions)
	{
		if (!FGoapTestAssertions::Matches(Current.State, Action.Precondition))
		{
			continue;
		}
		const FGoapFactMask Next = FGoapTestAssertions::Apply(Current.State, Action.Effect);
		if (Next == Current.State)
		{
			continue;
		}
		// At most 12 positive 32-bit costs fit in a 64-bit total.
		const FGoapPlanCost NextCost = Current.Cost + Action.Cost;
		if (NextCost > Request.Limits.MaxCost)
		{
			++Result.Counters.CostPrunedTransitions;
			continue;
		}
		if (!TryAdmit({Next, NextCost, Current.Depth + 1, Index, Action.Id}))
		{
			return false;
		}
	}
	return true;
}

bool FGoapReferenceSearch::TryAdmit(const FGoapReferenceNode& Node)
{
	const std::map<FKey, std::size_t>::const_iterator Previous = Best.find({Node.State, Node.Depth});
	if (Previous != Best.end() && Nodes[Previous->second].Cost <= Node.Cost)
	{
		return true;
	}
	if (Nodes.size() == Request.Limits.NodeBudget)
	{
		return false;
	}
	Admit(Node);
	return true;
}

void FGoapReferenceSearch::Publish(std::size_t Index)
{
	const FGoapReferenceNode& Goal = Nodes[Index];
	Result.StepCount = Goal.Depth;
	Result.RequiredOutputCapacity = Goal.Depth;
	Result.TotalCost = Goal.Cost;
	if (Output.size() < Goal.Depth)
	{
		Result.Status = EGoapStatus::OutputTooSmall;
		return;
	}
	for (std::size_t Remaining = Goal.Depth; Remaining != 0; --Remaining)
	{
		Output[Remaining - 1] = Nodes[Index].Action;
		Index = Nodes[Index].Parent;
	}
	Result.Status = EGoapStatus::Found;
}
}

#endif
