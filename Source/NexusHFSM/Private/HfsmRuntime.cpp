#include "Hfsm/HfsmRuntime.h"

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
	if (Instance.Program == nullptr)
	{
		return {};
	}

	const FHfsmCandidate Candidate = SelectTransition(Instance, Events);
	Instance.PendingCompletions.fill(EHfsmTaskStatus::Inactive);
	if (Candidate.Transition != FHfsmLimits::InvalidId)
	{
		ChangePath(Instance, Instance.Program->Transitions[Candidate.Transition].Target, Events);
	}
	const EHfsmStatus Status = TickPath(Instance, Events);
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
	}
	return {};
}

FHfsmStateId FHfsmRuntime::GetActiveLeaf(const FHfsmInstance& Instance) noexcept
{
	return Instance.PathSize == 0 ? FHfsmLimits::InvalidId : Instance.ActivePath[Instance.PathSize - 1];
}
}
