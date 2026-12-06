#include "Hfsm/HfsmRuntime.h"

#include "HfsmInsights.h"

#include "Data/Structs/HfsmStateLookup.h"

namespace Nexus::HFSM
{
void FHfsmRuntime::ChangePath(FHfsmInstance& Instance, const FHfsmStateId Target, const FHfsmEventMask Events) noexcept
{
	NEXUSHFSM_CPU_SCOPE(NexusHFSM_ChangePath);
	const FHfsmProgram& Program = *Instance.Program;
	const FHfsmStateLookup& TargetLookup = Program.Lookup[Target];
	FHfsmStateId StateId = TargetLookup.InitialLeaf;
	const FHfsmStateLookup& LeafLookup = Program.Lookup[StateId];
	const std::size_t DesiredSize = LeafLookup.Depth;
	std::array<FHfsmStateId, FHfsmLimits::MaxDepth> Desired{};
	for (std::size_t Depth = DesiredSize; Depth > 0; --Depth)
	{
		Desired[Depth - 1] = StateId;
		StateId = Program.States[StateId].Parent;
	}

	// A transition to a state already active re-enters that named state.
	std::size_t Retained = 0;
	while (Retained < Instance.PathSize && Retained + 1 < TargetLookup.Depth
		   && Instance.ActivePath[Retained] == Desired[Retained])
	{
		++Retained;
	}
	ExitSuffix(Instance, Retained, Events, EHfsmExitReason::Transition);
	for (std::size_t Depth = Retained; Depth < DesiredSize; ++Depth)
	{
		EnterState(Instance, Desired[Depth], Events);
	}
	Instance.bHasActiveTransitions = LeafLookup.bHasPathTransitions;
}

void FHfsmRuntime::EnterState(FHfsmInstance& Instance, const FHfsmStateId StateId, const FHfsmEventMask Events) noexcept
{
	NEXUSHFSM_CPU_DETAIL_SCOPE(NexusHFSM_EnterState);
	const FHfsmProgram& Program = *Instance.Program;
	const FHfsmState& State = Program.States[StateId];
	Instance.ActivePath[Instance.PathSize] = StateId;
	++Instance.PathSize;
	const FHfsmBindingId End = State.FirstBinding + State.BindingCount;
	for (FHfsmBindingId Binding = State.FirstBinding; Binding < End; ++Binding)
	{
		Instance.Statuses[Binding] = EHfsmTaskStatus::Running;
		const FHfsmTaskArgs Args{StateId, Binding, Events};
		Program.Tasks[Program.Bindings[Binding].Task].Enter(Instance.Host, Args);
	}
}

void FHfsmRuntime::ExitSuffix(FHfsmInstance& Instance, const std::size_t RetainedDepth, const FHfsmEventMask Events,
	const EHfsmExitReason Reason) noexcept
{
	const FHfsmProgram& Program = *Instance.Program;
	NEXUSHFSM_CPU_DETAIL_SCOPE(NexusHFSM_ExitSuffix);
	while (Instance.PathSize > RetainedDepth)
	{
		const std::size_t Depth = Instance.PathSize - 1;
		const FHfsmStateId StateId = Instance.ActivePath[Depth];
		const FHfsmState& State = Program.States[StateId];
		for (FHfsmBindingId End = State.FirstBinding + State.BindingCount; End > State.FirstBinding; --End)
		{
			const FHfsmBindingId Binding = End - 1;
			const FHfsmTaskArgs Args{StateId, Binding, Events};
			Program.Tasks[Program.Bindings[Binding].Task].Exit(Instance.Host, Args, Reason);
			Instance.Statuses[Binding] = EHfsmTaskStatus::Inactive;
			Instance.WakeMasks[Binding] = 0;
		}
		Instance.bHasCompleted[Depth] = false;
		Instance.PendingCompletions[Depth] = EHfsmTaskStatus::Inactive;
		Instance.ActivePath[Depth] = FHfsmLimits::InvalidId;
		--Instance.PathSize;
	}
}
}
