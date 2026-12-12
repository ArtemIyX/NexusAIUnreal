#pragma once

#include "Scheduler/Data/Enums/ESchedulerBackend.h"
#include "Scheduler/Data/Enums/ESchedulerStatus.h"
#include "Scheduler/Data/Structs/FSchedulerDegradationConfig.h"
#include "Scheduler/Data/Structs/FSchedulerSliceDefinition.h"
#include "Scheduler/Data/Structs/FSchedulerState.h"
#include "Scheduler/Data/Structs/FSchedulerTickResult.h"
#include "Scheduler/SchedulerApi.h"
#include "Scheduler/Data/Structs/FSchedulerConfigView.h"
#include "Scheduler/Data/Structs/FSchedulerPreparation.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include "Scheduler/SchedulerLimits.h"
#include <array>
#include <cstddef>
#include <memory>
#include <span>
#include <vector>

namespace Nexus::Scheduler
{
struct FSchedulerCadenceParams;
struct FSchedulerCandidate;
struct FSchedulerConfig;
struct FSchedulerEligibility;
struct FSchedulerIdOrder;
struct FSchedulerSliceTick;
struct FSchedulerRequest;
struct FSchedulerTickInput;
struct FSchedulerTickOutput;
struct FSchedulerTickPlan;

// The caller serializes access and owns all queues and dispatch.
class NEXUSSCHEDULER_API FScheduler final
{
public:
	FScheduler() noexcept;
	~FScheduler();
	FScheduler(const FScheduler& Other);
	FScheduler& operator=(const FScheduler& Other);
	FScheduler(FScheduler&& Other) noexcept;
	FScheduler& operator=(FScheduler&& Other) noexcept;

	// Successful initialization copies configuration, resets tick history, and prepares all scratch.
	// Empty slice tables and zero request limits are valid for empty ticks.
	// Failed initialization preserves the previously committed configuration and state.
	[[nodiscard]] ESchedulerStatus Initialize(const FSchedulerConfig& Config);
	[[nodiscard]] static ESchedulerStatus MeasureView(const FSchedulerConfigView& Config, FSchedulerPreparation& Out) noexcept;
	[[nodiscard]] ESchedulerStatus InitializeView(const FSchedulerConfigView& Config) noexcept;
	[[nodiscard]] ESchedulerStatus TryClone(FScheduler& Out) const noexcept;
	[[nodiscard]] FSchedulerPreparation ReadPreparation() const noexcept { return Preparation; }

	// Tick zero is valid. Each successful tick must be greater than the previous one.
	// Outputs must be disjoint from all input storage and from each other.
	// On failure only the returned Status is meaningful. State and output spans are untouched.
	// On success only the reported prefixes are written, in ascending work/slice ID order.
	// Admission order is protected first (emergency before other protected classes), then aged
	// optional backlog before regular optional work. Older aged backlog wins. Remaining ties
	// use class (emergency, engaged, normal, background), descending base priority, and ascending work ID.
	// Cadence gates new periodic work before optional policy shedding. Due backlog and explicit events bypass cadence.
	// Current policy applies to this tick. The pressure sample controls the level for the next successful tick.
	[[nodiscard]] FSchedulerTickResult PlanTick(const FSchedulerTickInput& Input, const FSchedulerTickOutput& Output);

	[[nodiscard]] bool IsInitialized() const noexcept { return bIsInitialized; }
	[[nodiscard]] FSchedulerState ReadState() const noexcept { return State; }
	// Reports the selected supported ISA. Stage size gates can still choose scalar work.
	[[nodiscard]] ESchedulerBackend ReadBackend() const noexcept { return Backend; }
	[[nodiscard]] static bool IsBackendAvailable(ESchedulerBackend Candidate) noexcept;

private:
	[[nodiscard]] static bool IsRequestValid(const FSchedulerRequest& Request, FSchedulerTick Tick) noexcept;
	[[nodiscard]] static bool HasOutputOverlap(
		const FSchedulerTickInput& Input, const FSchedulerTickOutput& Output) noexcept;
	[[nodiscard]] static bool DoRangesOverlap(
		std::span<const std::byte> First, std::span<const std::byte> Second) noexcept;

	[[nodiscard]] ESchedulerStatus ValidateTick(
		const FSchedulerTickInput& Input, const FSchedulerTickOutput& Output, FSchedulerTickPlan& Plan) const;
	[[nodiscard]] ESchedulerStatus ValidateRequests(const FSchedulerTickInput& Input, FSchedulerTickPlan& Plan) const;
	[[nodiscard]] ESchedulerStatus ValidateBudgets(const FSchedulerTickInput& Input, FSchedulerTickPlan& Plan) const;
	[[nodiscard]] ESchedulerStatus ResolveRequest(
		const FSchedulerRequest& Request, bool bIsValid, FSchedulerTickPlan& Plan) const;
	[[nodiscard]] ESchedulerStatus PrepareWorkOrder(const FSchedulerTickInput& Input, FSchedulerTickPlan& Plan) const;
	[[nodiscard]] ESchedulerStatus PrepareUnorderedWorkOrder(
		const FSchedulerTickInput& Input, FSchedulerTickPlan& Plan) const;
	[[nodiscard]] static ESchedulerStatus PrepareDenseWorkOrder(
		const FSchedulerTickInput& Input, FSchedulerWorkId Lowest, FSchedulerCount SlotCount, FSchedulerTickPlan& Plan);
	[[nodiscard]] std::size_t FindSliceIndex(FSchedulerSliceId SliceId) const noexcept;
	[[nodiscard]] ESchedulerBackend SortBackend(std::size_t Count, bool bIsEnabled) const noexcept;
	[[nodiscard]] ESchedulerBackend FilterBackend() const noexcept
	{
		return bUseSimdFilters ? Backend : ESchedulerBackend::ScalarFast;
	}

	[[nodiscard]] static FSchedulerCadenceParams PrepareCadence(FSchedulerTick Tick, FSchedulerTick Period) noexcept;
	[[nodiscard]] static FSchedulerEligibility Classify(const FSchedulerRequest& Request,
		const FSchedulerSliceTick& Slice, FSchedulerBudgetUnits GlobalCapacity,
		FSchedulerBudgetUnits SliceCapacity) noexcept;
	static void Admit(
		const FSchedulerTickInput& Input, const FSchedulerCandidate& Candidate, FSchedulerTickPlan& Plan) noexcept;
	void AdmitPreparedCandidates(const FSchedulerTickInput& Input, FSchedulerTickPlan& Plan) const;
	static void AdmitCanonicalGroups(const FSchedulerTickInput& Input, FSchedulerTickPlan& Plan);
	static void AdmitCanonicalGroup(const FSchedulerTickInput& Input, std::span<const FSchedulerCandidate> Group,
		FSchedulerTickPlan& Plan) noexcept;
	void EmitCandidate(const FSchedulerRequest& Request, FSchedulerCount InputIndex,
		const FSchedulerEligibility& Eligibility, FSchedulerTickPlan& Plan) const;
	void PrepareCandidates(const FSchedulerTickInput& Input, FSchedulerTickPlan& Plan) const;
	void PrepareOneCandidate(const FSchedulerTickInput& Input, FSchedulerCount Index, FSchedulerTickPlan& Plan) const;
	void PrepareSliceFacts(FSchedulerTickPlan& Plan) const;
	static void PublishDecisions(const FSchedulerTickPlan& Plan, const FSchedulerTickOutput& Output);
	[[nodiscard]] FSchedulerState EvaluateNextState(const FSchedulerTickInput& Input) const noexcept;

	struct FStoredSchedulerSlice
	{
		FSchedulerSliceId SliceId = 0;
		FSchedulerTick BasePeriodTicks = 1;
		bool bIsProtected = false;
		std::array<FSchedulerOptionalPolicy, FSchedulerLimits::MaxLevels> OptionalPolicies{};
	};
	RuntimeSupport::FBuffer<FStoredSchedulerSlice> Slices;
	RuntimeSupport::TUnique<FSchedulerTickPlan> TickScratch;
	FSchedulerPreparation Preparation{};
	ESchedulerBackend Backend = ESchedulerBackend::ScalarFast;
	bool bUseSimdIdSort = false;
	bool bUseSimdCandidateSort = false;
	bool bUseSimdFilters = false;
	bool bIsAutomaticSort = false;
	FSchedulerCount MaxRequests = 0;
	FSchedulerTick AgingWaitTicks = 0;
	FSchedulerDegradationConfig Degradation;
	FSchedulerState State;
	bool bIsInitialized = false;
};
}
