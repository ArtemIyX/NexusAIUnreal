#include "Hfsm/HfsmRuntime.h"

#include "HfsmInsights.h"

#include "Data/Structs/HfsmCandidate.h"

namespace Nexus::HFSM
{
FHfsmResult FHfsmRuntime::Start(const FHfsmProgram& Program, FHfsmInstance& Instance, void* const Host) noexcept
{
	if (Instance.Program != nullptr)
	{
		return {EHfsmStatus::AlreadyRunning, GetActiveLeaf(Instance)};
	}
	if (!Program.IsPrepared())
	{
		return {EHfsmStatus::NotPrepared};
	}
	if (Instance.Statuses.size() < Program.GetRequiredBindingCount())
	{
		return {EHfsmStatus::InsufficientStorage};
	}

	Instance.Program = &Program;
	Instance.Host = Host;
	ChangePath(Instance, Program.Root, 0);
	return {EHfsmStatus::Running, GetActiveLeaf(Instance)};
}

FHfsmResult FHfsmRuntime::Step(FHfsmInstance& Instance, const FHfsmEventMask Events) noexcept
{
	NEXUSHFSM_CPU_SCOPE(NexusHFSM_Step);
	if (Instance.Program == nullptr)
	{
		return {};
	}

	if (Instance.bIsParked && (Instance.ParkedEvents & Events) == 0)
	{
		NEXUSHFSM_CPU_DETAIL_SCOPE(NexusHFSM_ParkedEarlyOut);
		return {EHfsmStatus::Waiting, GetActiveLeaf(Instance)};
	}

	const FHfsmCandidate Candidate =
		Instance.bHasActiveTransitions ? SelectTransition(Instance, Events) : FHfsmCandidate{};
	Instance.PendingCompletions.fill(EHfsmTaskStatus::Inactive);
	if (Candidate.Transition != FHfsmLimits::InvalidId)
	{
		ChangePath(Instance, Instance.Program->Transitions[Candidate.Transition].Target, Events);
	}
	const EHfsmStatus Status = TickPath(Instance, Events);
	Instance.bIsParked = Status == EHfsmStatus::Waiting;
	if (Instance.bIsParked)
	{
		Instance.ParkedEvents = CollectParkedEvents(Instance);
	}
	return {Status, GetActiveLeaf(Instance), Candidate.Transition, Candidate.CompletingState};
}

FHfsmResult FHfsmRuntime::Stop(FHfsmInstance& Instance, const EHfsmExitReason Reason) noexcept
{
	if (Reason != EHfsmExitReason::Stopped && Reason != EHfsmExitReason::Interrupted)
	{
		return {EHfsmStatus::InvalidStopReason, GetActiveLeaf(Instance)};
	}
	if (Instance.Program != nullptr)
	{
		ExitSuffix(Instance, 0, 0, Reason);
		Instance.Program = nullptr;
		Instance.Host = nullptr;
		Instance.bIsParked = false;
		Instance.bHasActiveTransitions = false;
		Instance.ParkedEvents = 0;
	}
	return {};
}

FHfsmStateId FHfsmRuntime::GetActiveLeaf(const FHfsmInstance& Instance) noexcept
{
	return Instance.PathSize == 0 ? FHfsmLimits::InvalidId : Instance.ActivePath[Instance.PathSize - 1];
}
}
