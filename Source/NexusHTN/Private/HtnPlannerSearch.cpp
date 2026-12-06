#include "HtnPlannerSearch.h"
#include "Data/Structs/HtnChoice.h"
#include "Htn/HtnDomain.h"
#include "Htn/Data/Structs/HtnPlanOutput.h"
#include "Htn/Data/Structs/HtnRequest.h"
#include "Htn/HtnWorkspace.h"

#include <algorithm>

namespace Nexus::HTN
{
FHtnPlannerSearch::FHtnPlannerSearch(
	const FHtnDomain& InDomain, const FHtnRequest& Request, FHtnWorkspace& InWorkspace) noexcept
	: Domain(InDomain)
	, Workspace(InWorkspace)
	, Limits(Request.Limits)
	, Facts(Request.InitialFacts)
{
}

FHtnResult FHtnPlannerSearch::Run(const FHtnTaskRef& Root, const FHtnPlanOutput& Output) noexcept
{
	if (Workspace.Agenda.empty())
	{
		Result.Status = EHtnStatus::WorkspaceTooSmall;
		Result.Limit = EHtnLimitKind::AgendaNodes;
		return Result;
	}

	Push(Root, 1);
	while (AgendaCursor != FHtnAgendaNode::NoNode)
	{
		const FHtnAgendaNode Node = Workspace.Agenda[AgendaCursor];
		if (Node.Depth > Limits.MaxDepth)
		{
			Result.Status = EHtnStatus::BudgetExceeded;
			Result.Limit = EHtnLimitKind::Depth;
			return Result;
		}
		if (!TakeOperation())
		{
			return Result;
		}

		AgendaCursor = Node.Next;
		const bool bHasContinuation = Node.Task.Kind == EHtnTaskKind::Primitive
										? DispatchPrimitive(Node.Task.Index)
										: DispatchCompound(Node.Task.Index, Node.Depth);
		if (!bHasContinuation)
		{
			return Result;
		}
	}
	Publish(Output);
	return Result;
}

bool FHtnPlannerSearch::Exhaust(const EHtnStatus Status, const EHtnLimitKind Limit) noexcept
{
	Result.Status = Status;
	Result.Limit = Limit;
	return false;
}

bool FHtnPlannerSearch::TakeOperation() noexcept
{
	if (Result.Stats.Operations == Limits.MaxOperations)
	{
		return Exhaust(EHtnStatus::BudgetExceeded, EHtnLimitKind::Operations);
	}
	++Result.Stats.Operations;
	return true;
}

bool FHtnPlannerSearch::Matches(const FHtnCondition& Condition, const FHtnFactMask Facts) noexcept
{
	return (Facts & Condition.RequiredTrue) == Condition.RequiredTrue && (Facts & Condition.RequiredFalse) == 0;
}

bool FHtnPlannerSearch::DispatchPrimitive(const FHtnTaskId Id) noexcept
{
	const FHtnPrimitive& Primitive = Domain.GetPrimitives()[Id];
	if (!Matches(Primitive.Condition, Facts))
	{
		return AdvanceChoice();
	}
	if (StepCount == Workspace.Steps.size())
	{
		return Exhaust(EHtnStatus::WorkspaceTooSmall, EHtnLimitKind::Steps);
	}
	Workspace.Steps[StepCount] = {Id, Primitive.OperatorId, Primitive.PayloadId};
	++StepCount;
	Result.Stats.PeakSteps = std::max(Result.Stats.PeakSteps, StepCount);
	Facts = (Facts & ~Primitive.Effects.ClearMask) | Primitive.Effects.SetMask;
	return true;
}

bool FHtnPlannerSearch::DispatchCompound(const FHtnTaskId Id, const FHtnDepth Depth) noexcept
{
	if (ChoiceCount == Workspace.Choices.size())
	{
		return Exhaust(EHtnStatus::WorkspaceTooSmall, EHtnLimitKind::Choices);
	}
	const FHtnCompound& Compound = Domain.GetCompounds()[Id];

	// Keep this choice after its subtree finishes: a pending sibling can invalidate it later.
	Workspace.Choices[ChoiceCount] = {Id, Depth, Facts, AgendaCursor, ArenaCount, StepCount, TraceCount,
		Compound.FirstMethod, Compound.FirstMethod + Compound.MethodCount};
	++ChoiceCount;
	Result.Stats.PeakChoices = std::max(Result.Stats.PeakChoices, ChoiceCount);
	return AdvanceChoice();
}

bool FHtnPlannerSearch::AdvanceChoice() noexcept
{
	while (ChoiceCount != 0)
	{
		FHtnChoice& Choice = Workspace.Choices[ChoiceCount - 1];
		if (TraceCount != Choice.TraceCount)
		{
			Restore(Choice);
			++Result.Stats.Backtracks;
		}
		while (Choice.NextMethod < Choice.EndMethod)
		{
			if (!TakeOperation())
			{
				return false;
			}
			const FHtnMethodId Id = Domain.GetRankedMethods()[Choice.NextMethod];
			++Choice.NextMethod;
			if (Matches(Domain.GetMethods()[Id].Condition, Choice.Facts))
			{
				return ExpandMethod(Choice, Id);
			}
		}
		--ChoiceCount;
	}
	return false;
}

void FHtnPlannerSearch::Restore(const FHtnChoice& Choice) noexcept
{
	Facts = Choice.Facts;
	AgendaCursor = Choice.AgendaCursor;
	ArenaCount = Choice.ArenaCount;
	StepCount = Choice.StepCount;
	TraceCount = Choice.TraceCount;
}

bool FHtnPlannerSearch::ExpandMethod(const FHtnChoice& Choice, const FHtnMethodId Id) noexcept
{
	const FHtnMethod& Method = Domain.GetMethods()[Id];
	if (TraceCount == Workspace.Trace.size())
	{
		return Exhaust(EHtnStatus::WorkspaceTooSmall, EHtnLimitKind::TraceEntries);
	}
	if (Method.SubtaskCount > Workspace.Agenda.size() - ArenaCount)
	{
		return Exhaust(EHtnStatus::WorkspaceTooSmall, EHtnLimitKind::AgendaNodes);
	}

	Workspace.Trace[TraceCount] = {Choice.Compound, Id, Choice.Depth};
	++TraceCount;
	Result.Stats.PeakTraceEntries = std::max(Result.Stats.PeakTraceEntries, TraceCount);

	const std::span<const FHtnTaskRef> Subtasks = Domain.GetSubtasks();
	for (FHtnIndex Count = Method.SubtaskCount; Count != 0; --Count)
	{
		Push(Subtasks[Method.FirstSubtask + (Count - 1)], Choice.Depth + 1);
	}
	return true;
}

void FHtnPlannerSearch::Push(const FHtnTaskRef& Task, const FHtnDepth Depth) noexcept
{
	// Nodes below the watermark remain immutable so a restored cursor can reach consumed siblings.
	Workspace.Agenda[ArenaCount] = {Task, Depth, AgendaCursor};
	AgendaCursor = ArenaCount;
	++ArenaCount;
	Result.Stats.PeakAgendaNodes = std::max(Result.Stats.PeakAgendaNodes, ArenaCount);
}

void FHtnPlannerSearch::Publish(const FHtnPlanOutput& Output) noexcept
{
	Result.StepCount = StepCount;
	Result.TraceCount = TraceCount;
	if (StepCount > Output.Steps.size() || TraceCount > Output.Trace.size())
	{
		Result.Status = EHtnStatus::OutputTooSmall;
		Result.Limit = EHtnLimitKind::Output;
		return;
	}
	if (StepCount != 0)
	{
		std::copy_n(Workspace.Steps.begin(), StepCount, Output.Steps.begin());
	}
	if (TraceCount != 0)
	{
		std::copy_n(Workspace.Trace.begin(), TraceCount, Output.Trace.begin());
	}
	Result.Status = EHtnStatus::Found;
	Result.FinalFacts = Facts;
}
}
