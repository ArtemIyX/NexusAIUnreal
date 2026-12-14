#include "Hfsm/HfsmProgram.h"
#include "HfsmInsights.h"
#include "Data/Structs/HfsmStateLookup.h"
#include "Data/Structs/HfsmTransitionOrder.h"
#include <algorithm>
#include <numeric>

namespace Nexus::HFSM
{
FHfsmProgram::FHfsmProgram() noexcept = default;
FHfsmProgram::~FHfsmProgram() = default;

FHfsmDiagnostic FHfsmProgram::Prepare(const FHfsmProgramDefinition& Definition, const FHfsmPreparationLimits& Limits) noexcept
{
	NEXUSHFSM_CPU_SCOPE(NexusHFSM_Prepare);
	if (IsPrepared())
	{
		return {EHfsmValidationError::AlreadyPrepared};
	}
	FHfsmPreparationCapacity Capacity;
	const auto Measured = MeasurePreparation(Definition, Limits, Capacity);
	if (Measured.Error != EHfsmValidationError::None)
	{
		return Measured;
	}
	FHfsmProgram Candidate;
	RuntimeSupport::FBuffer<std::uint8_t> Claimed;
	RuntimeSupport::FBuffer<FHfsmStateId> SeenFrom;
	auto Copy = []<class T>(std::span<const T> Source, RuntimeSupport::FBuffer<T>& Destination)
	{
		return Source.empty() || Destination.TryAssign(Source.begin(), Source.end());
	};
	if (!Copy(Definition.States, Candidate.States) || !Copy(Definition.Bindings, Candidate.Bindings)
		|| !Copy(Definition.Tasks, Candidate.Tasks) || !Copy(Definition.Guards, Candidate.Guards)
		|| !Copy(Definition.Transitions, Candidate.Transitions)
		|| !Candidate.Lookup.TryResize(Definition.States.size())
		|| !Candidate.RankedTransitions.TryResize(Definition.Transitions.size())
		|| !Claimed.TryResize(Definition.Bindings.size()) || !SeenFrom.TryResize(Definition.States.size()))
	{
		return {EHfsmValidationError::AllocationFailure};
	}
	const auto BindingsResult = ValidateBindings(Definition, {Claimed.data(), Claimed.size()});
	if (BindingsResult.Error != EHfsmValidationError::None)
	{
		return BindingsResult;
	}
	const auto Hierarchy = BuildHierarchy(Definition.States, {Candidate.Lookup.data(), Candidate.Lookup.size()},
		{SeenFrom.data(), SeenFrom.size()}, Candidate.Root);
	if (Hierarchy.Error != EHfsmValidationError::None)
	{
		return Hierarchy;
	}
	BuildTransitions(Definition.Transitions, {Candidate.Lookup.data(), Candidate.Lookup.size()},
		{Candidate.RankedTransitions.data(), Candidate.RankedTransitions.size()});
	if (!Definition.Transitions.empty())
	{
		BuildPathTransitionFlags(Definition.States, {Candidate.Lookup.data(), Candidate.Lookup.size()});
	}
	States.swap(Candidate.States);
	Bindings.swap(Candidate.Bindings);
	Tasks.swap(Candidate.Tasks);
	Guards.swap(Candidate.Guards);
	Transitions.swap(Candidate.Transitions);
	Lookup.swap(Candidate.Lookup);
	RankedTransitions.swap(Candidate.RankedTransitions);
	Root = Candidate.Root;
	return {};
}

void FHfsmProgram::BuildTransitions(std::span<const FHfsmTransition> Definition, std::span<FHfsmStateLookup> Lookup,
	std::span<FHfsmTransitionId> Ranked) noexcept
{
	std::iota(Ranked.begin(), Ranked.end(), FHfsmTransitionId{0});
	std::sort(Ranked.begin(), Ranked.end(), FHfsmTransitionOrder{Definition});
	for (std::size_t Index = 0; Index < Ranked.size(); ++Index)
	{
		const auto& Transition = Definition[Ranked[Index]];
		auto& Source = Lookup[Transition.Source];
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
}
}
