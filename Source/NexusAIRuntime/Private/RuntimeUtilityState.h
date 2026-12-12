#pragma once

#include "AIRuntime/RuntimeUtility.h"
#include "AIRuntime/RuntimeStage.h"
#include "Utility/UtilityAgentKernel.h"
#include "Utility/UtilityRuntimeEvaluator.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include "Scheduler/Scheduler.h"
#include "Scheduler/Data/Structs/FSchedulerConfigView.h"
#include "Scheduler/Data/Structs/FSchedulerTickInput.h"
#include "Scheduler/Data/Structs/FSchedulerTickOutput.h"

namespace Nexus::AIRuntime
{
struct FInstanceState;
struct FRuntimeConfig;

struct FRuntimeUtilitySlot
{
	Utility::FUtilityAgentKernel Kernel;
	Utility::FUtilityRuntimeProfileLease Preferred;
	std::optional<std::uint64_t> FirstEligible;
	std::uint64_t EligibilityCount = 0;
	std::uint64_t DeferralCount = 0;
	Utility::FUtilityProfileError LastError;
	std::uint32_t HistoryStart = 0;
	std::uint32_t HistoryCount = 0;
	bool bFar = false;
};

struct FRuntimeUtilityState
{
	[[nodiscard]] static ERuntimeStatus Measure(const FRuntimeConfig& Config, std::uint64_t Budget, std::uint64_t& Out) noexcept;
	[[nodiscard]] ERuntimeStatus Prepare(const FRuntimeConfig& Config, std::uint64_t Bytes) noexcept;
	[[nodiscard]] ERuntimeStatus Execute(FInstanceState& State, std::uint64_t Tick) noexcept;
	void Remove(std::size_t Index) noexcept;
	RuntimeSupport::FBuffer<FRuntimeUtilitySlot> Slots;
	RuntimeSupport::FBuffer<FUtilityDecisionRecord> History;
	RuntimeSupport::FBuffer<std::size_t> Indices;
	RuntimeSupport::FBuffer<Scheduler::FSchedulerRequest> Requests;
	RuntimeSupport::FBuffer<Scheduler::FSchedulerDecision> Decisions;
	Utility::FUtilityRuntimeEvaluator Evaluator;
	Scheduler::FScheduler Planner;
	FUtilityServiceFrame Frame;
};

class FUtilityAdapterStage final : public IRuntimeStage
{
public:
	FUtilityAdapterStage() noexcept = default;
	[[nodiscard]] std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
private:
	void ResetForInstance() noexcept override {}
	ERuntimeStatus Execute(FStageContext& Context) noexcept override;
};
}
