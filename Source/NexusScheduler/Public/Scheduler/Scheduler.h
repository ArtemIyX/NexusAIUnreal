#pragma once

#include "Scheduler/Data/Enums/ESchedulerStatus.h"
#include "Scheduler/Data/Structs/FSchedulerDegradationConfig.h"
#include "Scheduler/Data/Structs/FSchedulerSliceDefinition.h"
#include "Scheduler/Data/Structs/FSchedulerState.h"
#include "Scheduler/Data/Structs/FSchedulerTickResult.h"
#include "Scheduler/SchedulerApi.h"
#include <cstddef>
#include <span>
#include <vector>

namespace Nexus::Scheduler
{
struct FSchedulerCandidate;
struct FSchedulerConfig;
struct FSchedulerDecision;
struct FSchedulerRequest;
struct FSchedulerTickInput;
struct FSchedulerTickOutput;
struct FSchedulerTickPlan;

// The caller serializes access and owns all queues and dispatch.
class NEXUSSCHEDULER_API FScheduler final
{
public:
	// Successful initialization copies configuration and resets tick history.
	// Empty slice tables and zero request limits are valid for empty ticks.
	// Failed initialization preserves the previously committed configuration and state.
	[[nodiscard]] ESchedulerStatus Initialize(const FSchedulerConfig& Config);

	// Tick zero is valid. Each successful tick must be greater than the previous one.
	// Outputs must be disjoint from all input storage and from each other.
	// On failure only the returned Status is meaningful. State and output spans are untouched.
	// On success only the reported prefixes are written, in ascending work/slice ID order.
	[[nodiscard]] FSchedulerTickResult PlanTick(const FSchedulerTickInput& Input, const FSchedulerTickOutput& Output);

	[[nodiscard]] bool IsInitialized() const noexcept { return bIsInitialized; }
	[[nodiscard]] FSchedulerState ReadState() const noexcept { return State; }

private:
	[[nodiscard]] static ESchedulerStatus ValidateConfig(const FSchedulerConfig& Config) noexcept;
	[[nodiscard]] static bool SortBySliceId(
		const FSchedulerSliceDefinition& First, const FSchedulerSliceDefinition& Second) noexcept;
	[[nodiscard]] static bool IsPolicyValid(
		const FSchedulerSliceDefinition& Slice, FSchedulerLevel LevelCount) noexcept;
	[[nodiscard]] static bool IsRequestValid(const FSchedulerRequest& Request, FSchedulerTick Tick) noexcept;
	[[nodiscard]] static bool HasOutputOverlap(
		const FSchedulerTickInput& Input, const FSchedulerTickOutput& Output) noexcept;
	[[nodiscard]] static bool DoRangesOverlap(
		std::span<const std::byte> First, std::span<const std::byte> Second) noexcept;

	[[nodiscard]] ESchedulerStatus ValidateTick(
		const FSchedulerTickInput& Input, const FSchedulerTickOutput& Output) const;
	[[nodiscard]] ESchedulerStatus ValidateRequests(const FSchedulerTickInput& Input) const;
	[[nodiscard]] ESchedulerStatus ValidateBudgets(const FSchedulerTickInput& Input) const;
	[[nodiscard]] std::size_t FindSliceIndex(FSchedulerSliceId SliceId) const noexcept;

	[[nodiscard]] static bool IsDue(
		const FSchedulerRequest& Request, FSchedulerTick Tick, FSchedulerTick Period) noexcept;
	[[nodiscard]] static bool SortByAdmissionOrder(
		const FSchedulerCandidate& First, const FSchedulerCandidate& Second) noexcept;
	[[nodiscard]] static bool SortByWorkId(const FSchedulerDecision& First, const FSchedulerDecision& Second) noexcept;
	static void Admit(
		const FSchedulerCandidate& Candidate, FSchedulerTickPlan& Plan, FSchedulerBudgetUnits GlobalCapacity) noexcept;
	void PrepareCandidates(const FSchedulerTickInput& Input, FSchedulerTickPlan& Plan) const;
	void PrepareSliceSummaries(const FSchedulerTickInput& Input, FSchedulerTickPlan& Plan) const;

	std::vector<FSchedulerSliceDefinition> Slices;
	FSchedulerCount MaxRequests = 0;
	FSchedulerTick AgingWaitTicks = 0;
	FSchedulerDegradationConfig Degradation;
	FSchedulerState State;
	bool bIsInitialized = false;
};
}
