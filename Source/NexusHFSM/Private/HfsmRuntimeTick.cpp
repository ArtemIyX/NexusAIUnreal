#include "Hfsm/HfsmRuntime.h"

#include "HfsmInsights.h"

#include "Data/Structs/HfsmStateLookup.h"

namespace Nexus::HFSM
{
EHfsmStatus FHfsmRuntime::TickPath(FHfsmInstance& Instance, const FHfsmEventMask Events) noexcept
{
	NEXUSHFSM_CPU_SCOPE(NexusHFSM_TickPath);
	bool bNeedsStep = false;
	for (std::size_t Depth = 0; Depth < Instance.PathSize; ++Depth)
	{
		const FHfsmStateId StateId = Instance.ActivePath[Depth];
		bNeedsStep |= TickState(Instance, Depth, Events);
		bNeedsStep |= Instance.Program->Lookup[StateId].bHasPollingTransition;
	}
	return bNeedsStep ? EHfsmStatus::Running : EHfsmStatus::Waiting;
}

FHfsmEventMask FHfsmRuntime::CollectParkedEvents(const FHfsmInstance& Instance) noexcept
{
	NEXUSHFSM_CPU_DETAIL_SCOPE(NexusHFSM_CollectParkedEvents);
	const FHfsmProgram& Program = *Instance.Program;
	FHfsmEventMask Result = 0;
	for (const FHfsmStateId StateId : Instance.GetActivePath())
	{
		Result |= Program.Lookup[StateId].TransitionEvents;
		const FHfsmState& State = Program.States[StateId];
		for (const FHfsmEventMask Mask : std::span{Instance.WakeMasks}.subspan(State.FirstBinding, State.BindingCount))
		{
			Result |= Mask;
		}
	}
	return Result;
}

bool FHfsmRuntime::TickState(FHfsmInstance& Instance, const std::size_t Depth, const FHfsmEventMask Events) noexcept
{
	const FHfsmStateId StateId = Instance.ActivePath[Depth];
	const FHfsmState& State = Instance.Program->States[StateId];
	const FHfsmBindingId End = State.FirstBinding + State.BindingCount;
	std::size_t Succeeded = 0;
	bool bHasFailed = false;
	bool bHasRunnableTask = false;
	for (FHfsmBindingId Binding = State.FirstBinding; Binding < End; ++Binding)
	{
		TickTask(Instance, {StateId, Binding, Events});
		const EHfsmTaskStatus Status = Instance.Statuses[Binding];
		bHasRunnableTask |= Status == EHfsmTaskStatus::Running;
		bHasFailed |= Status == EHfsmTaskStatus::Failed;
		Succeeded += Status == EHfsmTaskStatus::Succeeded;
	}

	if (State.BindingCount == 0 || Instance.bHasCompleted[Depth])
	{
		return bHasRunnableTask;
	}
	const bool bHasSucceeded =
		State.Completion == EHfsmCompletionPolicy::Any ? Succeeded != 0 : Succeeded == State.BindingCount;
	if (bHasFailed || bHasSucceeded)
	{
		Instance.bHasCompleted[Depth] = true;
		Instance.PendingCompletions[Depth] = bHasFailed ? EHfsmTaskStatus::Failed : EHfsmTaskStatus::Succeeded;
		return true;
	}
	return bHasRunnableTask;
}

void FHfsmRuntime::TickTask(FHfsmInstance& Instance, const FHfsmTaskArgs& Args) noexcept
{
	EHfsmTaskStatus& Status = Instance.Statuses[Args.Binding];
	FHfsmEventMask& WakeMask = Instance.WakeMasks[Args.Binding];
	const bool bIsAwake = Status == EHfsmTaskStatus::Waiting && (WakeMask & Args.Events) != 0;
	if (Status != EHfsmTaskStatus::Running && !bIsAwake)
	{
		return;
	}

	const FHfsmProgram& Program = *Instance.Program;
	NEXUSHFSM_CPU_DETAIL_SCOPE(NexusHFSM_TickRunnableTask);
	const FHfsmTaskResult Result = Program.Tasks[Program.Bindings[Args.Binding].Task].Tick(Instance.Host, Args);
	const bool bIsWaiting = Result.Status == EHfsmTaskStatus::Waiting && Result.WakeMask != 0;
	const bool bIsNonWaiting = Result.WakeMask == 0
							&& (Result.Status == EHfsmTaskStatus::Running || Result.Status == EHfsmTaskStatus::Succeeded
								|| Result.Status == EHfsmTaskStatus::Failed);
	if (bIsWaiting || bIsNonWaiting)
	{
		Status = Result.Status;
		WakeMask = Result.WakeMask;
		return;
	}
	// Treat malformed results as failure so an invalid wait mask cannot park the agent forever.
	Status = EHfsmTaskStatus::Failed;
	WakeMask = 0;
}
}
