#include "UtilityWorldState.h"

#include "Utility/NexusUtilityWorldSubsystem.h"
#include "Scheduler/Data/Structs/FSchedulerConfig.h"
#include "Scheduler/Data/Structs/FSchedulerTickInput.h"

namespace Nexus::Utility
{
bool FUtilityWorldState::Prepare()
{
	using namespace Scheduler;
	constexpr FSchedulerTick NearPeriod = UNexusUtilityWorldSubsystem::NearPeriod;
	constexpr FSchedulerTick FarPeriod = UNexusUtilityWorldSubsystem::FarPeriod;
	const std::array<FSchedulerSliceDefinition, SliceCount> Slices{{
		{NearSlice, NearPeriod, false, {{true, NearPeriod}}},
		{FarSlice, FarPeriod, false, {{true, FarPeriod}}}
	}};
	const FSchedulerConfig Settings{.Slices = Slices, .MaxRequests = MaxAgents, .Backend = ESchedulerBackend::ScalarFast};
	if (Planner.Initialize(Settings) != ESchedulerStatus::Success)
	{
		return false;
	}
	Agents.Reserve(MaxAgents);
	// Provision the scheduler's retained scratch at the maximum population before live ticks.
	for (int32 Index = 0; Index < MaxAgents; ++Index)
	{
		const FSchedulerWorkId Id = static_cast<FSchedulerWorkId>(MaxAgents - Index);
		Requests[Index] = {Id, Id, Index % 2 == 0 ? NearSlice : FarSlice, ESchedulerWorkClass::Normal, 0,
			AgentCost, AgentCost, ESchedulerDispatchKind::ExplicitEvent};
	}
	const std::array<FSchedulerSliceBudget, SliceCount> SliceBudgets{{{NearSlice, MaxAgents}, {FarSlice, MaxAgents}}};
	const FSchedulerTickInput Warmup{.Tick = 0, .Requests = Requests, .Budget = {MaxAgents, SliceBudgets}};
	const FSchedulerTickOutput Scratch{Decisions, Summaries};
	return Planner.PlanTick(Warmup, Scratch).Status == ESchedulerStatus::Success;
}
}
