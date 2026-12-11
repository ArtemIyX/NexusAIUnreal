#include "UtilityAgentHfsm.h"

#include "Hfsm/Data/Enums/HfsmValidationError.h"

#include <algorithm>

namespace Nexus::Utility
{
bool FUtilityAgentHfsm::Start(std::span<const std::uint32_t> StableBindings)
{
	using namespace HFSM;
	if (StableBindings.empty() || StableBindings.size() > MaxLeaves)
	{
		return false;
	}
	LeafCount = StableBindings.size();
	std::copy(StableBindings.begin(), StableBindings.end(), StableIds.begin());
	const std::span<std::uint32_t> Ids = std::span{StableIds}.first(LeafCount);
	std::sort(Ids.begin(), Ids.end());
	if (Ids.front() == 0 || std::adjacent_find(Ids.begin(), Ids.end()) != Ids.end())
	{
		return false;
	}

	std::array<FHfsmState, MaxStates> States;
	std::array<FHfsmTaskBinding, MaxBindings> Bindings;
	std::array<FHfsmTransition, MaxLeaves> Transitions;
	States[Root].InitialChild = Bootstrap;
	for (FUtilityIndex Index = 0; Index <= LeafCount; ++Index)
	{
		const FHfsmStateId Leaf = static_cast<FHfsmStateId>(Bootstrap + Index);
		States[Leaf] = {Root, FHfsmLimits::InvalidId, static_cast<FHfsmBindingId>(Index), 1};
		Bindings[Index] = {.Task = 0};
	}
	for (FUtilityIndex Index = 0; Index < LeafCount; ++Index)
	{
		const FHfsmStateId Leaf = static_cast<FHfsmStateId>(FirstLeaf + Index);
		Transitions[Index] = {Root, Leaf, EHfsmTrigger::Event, Reselect, 0};
	}
	const std::array<FHfsmTask, 1> Tasks{{{&Enter, &Tick, &Exit}}};
	const std::array<FHfsmGuard, 1> Guards{&MatchesPending};
	const FHfsmProgramDefinition Definition{std::span{States}.first(LeafCount + FirstLeaf),
		std::span{Bindings}.first(LeafCount + Bootstrap), Tasks, Guards, std::span{Transitions}.first(LeafCount)};
	if (Program.Prepare(Definition).Error != EHfsmValidationError::None)
	{
		return false;
	}
	return FHfsmRuntime::Start(Program, Instance, this).Status == EHfsmStatus::Running;
}

void FUtilityAgentHfsm::Stop() noexcept
{
	static_cast<void>(HFSM::FHfsmRuntime::Stop(Instance));
}

bool FUtilityAgentHfsm::Supports(std::uint32_t Binding) const noexcept
{
	return Resolve(Binding) != HFSM::FHfsmLimits::InvalidId;
}

HFSM::FHfsmStateId FUtilityAgentHfsm::Resolve(std::uint32_t Binding) const noexcept
{
	const std::span<const std::uint32_t> Ids = std::span{StableIds}.first(LeafCount);
	const std::span<const std::uint32_t>::iterator Index = std::lower_bound(Ids.begin(), Ids.end(), Binding);
	return Index != Ids.end() && *Index == Binding ? static_cast<HFSM::FHfsmStateId>(Index - Ids.begin()) + FirstLeaf
		: HFSM::FHfsmLimits::InvalidId;
}

bool FUtilityAgentHfsm::Apply(const FUtilityAgentChoice& Candidate, bool bForceReselect) noexcept
{
	using namespace HFSM;
	const FHfsmStateId Leaf = Resolve(Candidate.HfsmBinding);
	if (Leaf == FHfsmLimits::InvalidId)
	{
		return false;
	}
	if (!bForceReselect && Observation.Choice.Identity == Candidate.Identity
		&& Observation.Choice.HfsmBinding == Candidate.HfsmBinding)
	{
		Observation.Choice = Candidate;
		return true;
	}
	Pending = Candidate;
	PendingLeaf = Leaf;
	const FHfsmResult Result = FHfsmRuntime::Step(Instance, Reselect);
	PendingLeaf = FHfsmLimits::InvalidId;
	return Result.ActiveLeaf == Leaf && Result.Transition != FHfsmLimits::InvalidId && Observation.Choice == Candidate;
}

bool FUtilityAgentHfsm::MatchesPending(const void* Host, const HFSM::FHfsmGuardArgs& Args) noexcept
{
	return static_cast<const FUtilityAgentHfsm*>(Host)->PendingLeaf == Args.Target;
}

void FUtilityAgentHfsm::Enter(void* Host, const HFSM::FHfsmTaskArgs& Args) noexcept
{
	if (Args.State != Bootstrap)
	{
		FUtilityAgentObservation& Record = static_cast<FUtilityAgentHfsm*>(Host)->Observation;
		Record.LastEnter = Record.Choice;
		++Record.EnterCount;
	}
}

void FUtilityAgentHfsm::Exit(void* Host, const HFSM::FHfsmTaskArgs& Args, HFSM::EHfsmExitReason Reason) noexcept
{
	FUtilityAgentHfsm& Hfsm = *static_cast<FUtilityAgentHfsm*>(Host);
	if (Args.State != Bootstrap)
	{
		Hfsm.Observation.LastExit = Hfsm.Observation.Choice;
		++Hfsm.Observation.ExitCount;
	}
	if (Reason == HFSM::EHfsmExitReason::Transition)
	{
		// The outgoing callback sees its own choice. The pair is replaced before the incoming callback runs.
		Hfsm.Observation.Choice = Hfsm.Pending;
	}
}

HFSM::FHfsmTaskResult FUtilityAgentHfsm::Tick(void*, const HFSM::FHfsmTaskArgs&) noexcept
{
	return {HFSM::EHfsmTaskStatus::Waiting, Reselect};
}
}
