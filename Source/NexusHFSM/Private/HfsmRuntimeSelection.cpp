#include "Hfsm/HfsmRuntime.h"

#include "HfsmInsights.h"

#include "Data/Structs/HfsmCandidate.h"
#include "Data/Structs/HfsmStateLookup.h"

namespace Nexus::HFSM
{
FHfsmCandidate FHfsmRuntime::SelectTransition(const FHfsmInstance& Instance, const FHfsmEventMask Events) noexcept
{
	NEXUSHFSM_CPU_SCOPE(NexusHFSM_SelectTransition);
	const FHfsmProgram& Program = *Instance.Program;
	std::array<FHfsmCandidate, FHfsmLimits::MaxDepth> Candidates{};
	for (std::size_t Depth = 0; Depth < Instance.PathSize; ++Depth)
	{
		const FHfsmStateLookup& Source = Program.Lookup[Instance.ActivePath[Depth]];
		FHfsmCandidate& Candidate = Candidates[Depth];
		Candidate = {Source.FirstTransition, Source.FirstTransition + Source.TransitionCount, Depth};
		FindCandidate(Instance, Events, Candidate);
	}

	// Each source list is ranked by priority and declaration order. Scanning
	// the heads in path order supplies the shallower-source tie break.
	while (true)
	{
		FHfsmCandidate* Best = nullptr;
		for (std::size_t Depth = 0; Depth < Instance.PathSize; ++Depth)
		{
			FHfsmCandidate& Candidate = Candidates[Depth];
			if (Candidate.Transition == FHfsmLimits::InvalidId)
			{
				continue;
			}
			if (Best == nullptr
				|| Program.Transitions[Candidate.Transition].Priority > Program.Transitions[Best->Transition].Priority)
			{
				Best = &Candidate;
			}
		}
		if (Best == nullptr)
		{
			return {};
		}
		if (PassesGuard(Instance, *Best, Events))
		{
			return *Best;
		}
		FindCandidate(Instance, Events, *Best);
	}
}

void FHfsmRuntime::FindCandidate(
	const FHfsmInstance& Instance, const FHfsmEventMask Events, FHfsmCandidate& Candidate) noexcept
{
	const FHfsmProgram& Program = *Instance.Program;
	Candidate.Transition = FHfsmLimits::InvalidId;
	Candidate.CompletingState = FHfsmLimits::InvalidId;
	while (Candidate.Next < Candidate.End)
	{
		const FHfsmTransitionId Id = Program.RankedTransitions[Candidate.Next];
		++Candidate.Next;
		const FHfsmTransition& Transition = Program.Transitions[Id];
		switch (Transition.Trigger)
		{
			case EHfsmTrigger::PerStep:
			{
				Candidate.Transition = Id;
				return;
			}
			case EHfsmTrigger::Event:
			{
				if ((Events & Transition.EventMask) != 0)
				{
					Candidate.Transition = Id;
					return;
				}
				break;
			}
			case EHfsmTrigger::Success:
			case EHfsmTrigger::Failure:
			{
				const EHfsmTaskStatus Outcome =
					Transition.Trigger == EHfsmTrigger::Success ? EHfsmTaskStatus::Succeeded : EHfsmTaskStatus::Failed;
				Candidate.CompletingState = FindCompletion(Instance, Candidate.SourceDepth, Outcome);
				if (Candidate.CompletingState != FHfsmLimits::InvalidId)
				{
					Candidate.Transition = Id;
					return;
				}
				break;
			}
		}
	}
}

FHfsmStateId FHfsmRuntime::FindCompletion(
	const FHfsmInstance& Instance, const std::size_t SourceDepth, const EHfsmTaskStatus Outcome) noexcept
{
	for (std::size_t Depth = SourceDepth; Depth < Instance.PathSize; ++Depth)
	{
		if (Instance.PendingCompletions[Depth] == Outcome)
		{
			return Instance.ActivePath[Depth];
		}
	}
	return FHfsmLimits::InvalidId;
}

bool FHfsmRuntime::PassesGuard(
	const FHfsmInstance& Instance, FHfsmCandidate& Candidate, const FHfsmEventMask Events) noexcept
{
	const FHfsmProgram& Program = *Instance.Program;
	const FHfsmTransition& Transition = Program.Transitions[Candidate.Transition];
	if (Transition.Guard == FHfsmLimits::InvalidId)
	{
		return true;
	}

	NEXUSHFSM_CPU_DETAIL_SCOPE(NexusHFSM_EvaluateGuard);
	const FHfsmGuard Guard = Program.Guards[Transition.Guard];
	while (true)
	{
		const FHfsmGuardArgs Args{Transition.Source, Transition.Target, Candidate.CompletingState, Events, Transition.Guard};
		if (Guard(Instance.Host, Args))
		{
			return true;
		}
		if (Candidate.CompletingState == FHfsmLimits::InvalidId)
		{
			return false;
		}
		const EHfsmTaskStatus Outcome =
			Transition.Trigger == EHfsmTrigger::Success ? EHfsmTaskStatus::Succeeded : EHfsmTaskStatus::Failed;
		// Lookup depth is one-based, so it is the next path index to try.
		Candidate.CompletingState = FindCompletion(Instance, Program.Lookup[Candidate.CompletingState].Depth, Outcome);
		if (Candidate.CompletingState == FHfsmLimits::InvalidId)
		{
			return false;
		}
	}
}
}
