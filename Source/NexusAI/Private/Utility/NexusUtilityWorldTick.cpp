#include "Utility/NexusUtilityWorldSubsystem.h"

#include "UtilityInsights.h"
#include "UtilityWorldState.h"
#include "Scheduler/Data/Structs/FSchedulerTickInput.h"

#include "HAL/PlatformTime.h"

#include <limits>

void UNexusUtilityWorldSubsystem::RunTick()
{
	using namespace Nexus::Scheduler;
	using namespace Nexus::Utility;
	NEXUSUTILITY_SCOPE(NexusUtility_DecisionPhase);
	FUtilityWorldState& World = *State;
	const FSchedulerTick Previous = World.Frame.Tick;
	if (Previous == std::numeric_limits<FSchedulerTick>::max())
	{
		return;
	}
	World.Frame = {.Tick = Previous + 1};
	if (World.Agents.IsEmpty())
	{
		return;
	}
	const std::uint64_t StartCycles = World.bMeasure ? FPlatformTime::Cycles64() : 0;
	// Slots remain in ascending work-ID order. Expired weak references are compacted before planning.
	for (int32 Index = World.Agents.Num() - 1; Index >= 0; --Index)
	{
		if (!World.Agents[Index].Component.IsValid())
		{
			World.Agents.RemoveAt(Index, 1, EAllowShrinking::No);
		}
	}
	const int32 Count = World.Agents.Num();
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FUtilityWorldAgent& Slot = World.Agents[Index];
		const UNexusUtilityAgentComponent& Agent = *Slot.Component.Get();
		const bool bWoke = Agent.HasWake(World.Frame.Tick);
		const FSchedulerSliceId Slice = Agent.bUseFarCadence ? FUtilityWorldState::FarSlice : FUtilityWorldState::NearSlice;
		const ESchedulerWorkClass Class = bWoke ? ESchedulerWorkClass::Engaged
			: (Agent.bUseFarCadence ? ESchedulerWorkClass::Background : ESchedulerWorkClass::Normal);
		const ESchedulerDispatchKind Dispatch = bWoke ? ESchedulerDispatchKind::ExplicitEvent : ESchedulerDispatchKind::Periodic;
		World.Requests[Index] = {Slot.Id, Slot.Id, Slice, Class, 0, FUtilityWorldState::AgentCost,
			FUtilityWorldState::AgentCost, Dispatch, Slot.FirstEligible};
	}
	const std::array<FSchedulerSliceBudget, FUtilityWorldState::SliceCount> Budgets{{
		{FUtilityWorldState::NearSlice, World.Budget}, {FUtilityWorldState::FarSlice, World.Budget}
	}};
	const FSchedulerTickInput Input{.Tick = World.Frame.Tick, .Requests = std::span{World.Requests}.first(Count),
		.Budget = {World.Budget, Budgets}};
	const FSchedulerTickOutput Output{std::span{World.Decisions}.first(Count), World.Summaries};
	const FSchedulerTickResult Plan = World.Planner.PlanTick(Input, Output);
	if (Plan.Status != ESchedulerStatus::Success)
	{
		return;
	}
	World.Frame.Requests = Plan.DecisionCount;
	World.Frame.Runs = Plan.RunCount;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FSchedulerDecision& Decision = World.Decisions[Index];
		World.Agents[Index].FirstEligible = Decision.FirstEligibleTick;
		if (Decision.Disposition == ESchedulerDisposition::Run)
		{
			World.RunOrder[Decision.RunOrdinal] = Index;
		}
		else if (Decision.Disposition == ESchedulerDisposition::WaitingForCadence)
		{
			++World.Frame.Waits;
		}
		else
		{
			++World.Frame.Deferred;
		}
	}
	for (FSchedulerCount Ordinal = 0; Ordinal < Plan.RunCount; ++Ordinal)
	{
		const int32 Index = World.RunOrder[Ordinal];
		FUtilityWorldAgent& Slot = World.Agents[Index];
		const FSchedulerRequest& Request = World.Requests[Index];
		const FSchedulerTick Due = Request.FirstEligibleTick.value_or(World.Frame.Tick);
		const bool bWoke = Request.DispatchKind == ESchedulerDispatchKind::ExplicitEvent;
		UNexusUtilityAgentComponent* Agent = Slot.Component.Get();
		if (Agent && !Agent->RunUtility(World.Evaluator, World.Frame, Slot.Id, Due, bWoke, World.bMeasure))
		{
			Slot.FirstEligible = Due;
		}
	}
	if (World.bMeasure)
	{
		World.Frame.DecisionCycles = FPlatformTime::Cycles64() - StartCycles;
	}
}
