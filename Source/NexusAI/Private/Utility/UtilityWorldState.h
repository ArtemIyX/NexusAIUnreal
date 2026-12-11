#pragma once

#include "UtilityWorldAgent.h"
#include "Utility/UtilityRuntimeEvaluator.h"
#include "Utility/UtilityHostFrame.h"
#include "Scheduler/Scheduler.h"
#include "Scheduler/Data/Structs/FSchedulerRequest.h"
#include "Scheduler/Data/Structs/FSchedulerTickOutput.h"

namespace Nexus::Utility
{
class FUtilityWorldState
{
public:
	FUtilityWorldState() noexcept = default;
	[[nodiscard]] bool Prepare();

	static constexpr int32 MaxAgents = 1024;
	static constexpr std::uint32_t DefaultBudget = 64;
	static constexpr Scheduler::FSchedulerSliceId NearSlice = 1;
	static constexpr Scheduler::FSchedulerSliceId FarSlice = 2;
	static constexpr std::uint32_t SliceCount = 2;
	static constexpr Scheduler::FSchedulerBudgetUnits AgentCost = 1;

	Scheduler::FScheduler Planner;
	TArray<FUtilityWorldAgent> Agents;
	std::array<Scheduler::FSchedulerRequest, MaxAgents> Requests;
	std::array<Scheduler::FSchedulerDecision, MaxAgents> Decisions;
	std::array<Scheduler::FSchedulerSliceSummary, SliceCount> Summaries;
	std::array<int32, MaxAgents> RunOrder;
	FUtilityRuntimeEvaluator Evaluator;
	FUtilityHostFrame Frame;
	Scheduler::FSchedulerWorkId NextAgent = 1;
	std::uint32_t Budget = DefaultBudget;
	double TimeRemaining = 0.0;
	bool bMeasure = false;
};
}
