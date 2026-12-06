#include "Hfsm/HfsmProgram.h"

#include "HfsmInsights.h"

#include "Data/Structs/HfsmStateLookup.h"
#include "Data/Structs/HfsmTransitionOrder.h"

#include <algorithm>
#include <numeric>

namespace Nexus::HFSM
{
FHfsmProgram::FHfsmProgram() = default;
FHfsmProgram::~FHfsmProgram() = default;

FHfsmDiagnostic FHfsmProgram::Prepare(const FHfsmProgramDefinition& Definition)
{
	NEXUSHFSM_CPU_SCOPE(NexusHFSM_Prepare);
	if (IsPrepared())
	{
		return {EHfsmValidationError::AlreadyPrepared};
	}
	const FHfsmDiagnostic Tables = ValidateTables(Definition);
	if (Tables.Error != EHfsmValidationError::None)
	{
		return Tables;
	}

	std::vector<FHfsmStateLookup> NextLookup(Definition.States.size());
	FHfsmStateId NextRoot = FHfsmLimits::InvalidId;
	const FHfsmDiagnostic Hierarchy = BuildHierarchy(Definition.States, NextLookup, NextRoot);
	if (Hierarchy.Error != EHfsmValidationError::None)
	{
		return Hierarchy;
	}

	std::vector<FHfsmState> NextStates(Definition.States.begin(), Definition.States.end());
	std::vector<FHfsmTaskBinding> NextBindings(Definition.Bindings.begin(), Definition.Bindings.end());
	std::vector<FHfsmTask> NextTasks(Definition.Tasks.begin(), Definition.Tasks.end());
	std::vector<FHfsmGuard> NextGuards(Definition.Guards.begin(), Definition.Guards.end());
	std::vector<FHfsmTransition> NextTransitions(Definition.Transitions.begin(), Definition.Transitions.end());
	std::vector<FHfsmTransitionId> NextRankedTransitions = BuildTransitions(NextTransitions, NextLookup);
	if (!NextTransitions.empty())
	{
		BuildPathTransitionFlags(NextStates, NextLookup);
	}
	States.swap(NextStates);
	Bindings.swap(NextBindings);
	Tasks.swap(NextTasks);
	Guards.swap(NextGuards);
	Transitions.swap(NextTransitions);
	Lookup.swap(NextLookup);
	RankedTransitions.swap(NextRankedTransitions);
	Root = NextRoot;
	return {};
}

std::vector<FHfsmTransitionId> FHfsmProgram::BuildTransitions(
	const std::span<const FHfsmTransition> Definition, std::vector<FHfsmStateLookup>& Lookup)
{
	std::vector<FHfsmTransitionId> Ranked(Definition.size());
	std::iota(Ranked.begin(), Ranked.end(), FHfsmTransitionId{0});
	std::sort(Ranked.begin(), Ranked.end(), FHfsmTransitionOrder{Definition});

	for (std::size_t Index = 0; Index < Ranked.size(); ++Index)
	{
		const FHfsmTransition& Transition = Definition[Ranked[Index]];
		FHfsmStateLookup& Source = Lookup[Transition.Source];
		if (Source.TransitionCount == 0)
		{
			Source.FirstTransition = Index;
		}
		++Source.TransitionCount;
		Source.bHasPollingTransition |= Transition.Trigger == EHfsmTrigger::PerStep;
		if (Transition.Trigger == EHfsmTrigger::Event)
		{
			Source.TransitionEvents |= Transition.EventMask;
		}
	}
	return Ranked;
}
}
