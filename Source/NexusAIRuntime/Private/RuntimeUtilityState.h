#pragma once

#include "AIRuntime/RuntimeUtility.h"
#include "AIRuntime/RuntimeUtilityReplay.h"
#include "AIRuntime/RuntimeUtilityProtocol.h"
#include "RuntimeUtilityCatalogState.h"
#include "RuntimeUtilityCaptureState.h"
#include "AIRuntime/RuntimeStage.h"
#include "AIRuntime/RuntimeBlackboardBindings.h"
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
[[nodiscard]] inline ERuntimeStatus PublicationStatus(EUtilityPublicationStatus Status) noexcept
{
	switch (Status)
	{
		case EUtilityPublicationStatus::Ready: return ERuntimeStatus::Ready;
		case EUtilityPublicationStatus::Busy: return ERuntimeStatus::Busy;
		case EUtilityPublicationStatus::AllocationFailure: return ERuntimeStatus::AllocationFailure;
		case EUtilityPublicationStatus::Full:
		case EUtilityPublicationStatus::ByteCapacity: return ERuntimeStatus::CapacityExceeded;
		case EUtilityPublicationStatus::Closed: return ERuntimeStatus::InvalidTransition;
		case EUtilityPublicationStatus::NotPrepared: return ERuntimeStatus::NotPrepared;
		default: return ERuntimeStatus::UtilityFailure;
	}
}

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
	FUtilityDecisionRecord LastDecision;
};

struct FRuntimeUtilityCommandReply
{
	FUtilityCommandReply Reply;
	std::uint32_t CaptureOffset = 0;
	std::uint16_t CaptureLength = 0;
};

struct FRuntimeUtilityMappedSlot
{
	FAgentLogicalKey Key;
	std::uint32_t Slot = UINT32_MAX, ExternalCount = 0;
	std::array<Utility::FUtilityFactSample, Utility::FUtilityProfileLimits::MaxFacts> External;
	Utility::FUtilityProfileError Error;
};
struct FRuntimeUtilityState
{
	[[nodiscard]] static ERuntimeStatus Measure(const FRuntimeConfig& Config, std::uint64_t Budget, std::uint64_t& Out) noexcept;
	[[nodiscard]] ERuntimeStatus Prepare(const FRuntimeConfig& Config, std::uint64_t Bytes) noexcept;
	[[nodiscard]] ERuntimeStatus Execute(FInstanceState& State, std::uint64_t Tick) noexcept;
	void Remove(std::size_t Index) noexcept;
	[[nodiscard]] Utility::FUtilityProfileError ValidateMappedProfile(FAgentSourceKey Source, std::uint64_t AgentId, const Utility::FUtilityRuntimeProfile& Profile) const noexcept;
	[[nodiscard]] Utility::FUtilityProfileError SetExternalFacts(std::size_t Index, FAgentLogicalKey Key, const Utility::FUtilityRuntimeProfile& Profile, std::span<const Utility::FUtilityFactSample> Facts, bool bWake) noexcept;
	void ApplyMappedFacts(FInstanceState& State, std::uint64_t Tick) noexcept;
	[[nodiscard]] Utility::FUtilityProfileError MappedError(std::size_t Index, FAgentLogicalKey Key) const noexcept;
	[[nodiscard]] FRuntimeUtilityMappedSlot* MappingCache(std::size_t Index, FAgentLogicalKey Key) noexcept;
	const FRuntimeBlackboardBindings* Bindings = nullptr;
	RuntimeSupport::FBuffer<FRuntimeUtilityMappedSlot> MappedSlots;
	void CaptureCatalog(std::uint64_t Tick) noexcept;
	[[nodiscard]] ERuntimeStatus ApplyCommands(FInstanceState& State, FStageContext& Context) noexcept;
	[[nodiscard]] ERuntimeStatus CompleteCommands(FInstanceState& State, FStageContext& Context) noexcept;
	RuntimeSupport::TShared<FUtilityCatalogState> Catalog;
	RuntimeSupport::FBuffer<FUtilityCatalogVisibility> Visibility;
	FUtilityReplaySetup Setup;
	std::uint32_t VisibilityCount = 0;
	std::uint32_t VisiblePrefix = 0;
	std::uint32_t ReplayVisibility = 0;
	enum class EMode : std::uint8_t { Manual, Recording, Replay };
	EMode Mode = EMode::Manual;
	[[nodiscard]] bool IsManaged() const noexcept { return Mode != EMode::Manual; }

	RuntimeSupport::FBuffer<FRuntimeUtilitySlot> Slots;
	RuntimeSupport::FBuffer<FUtilityDecisionRecord> History;
	RuntimeSupport::FBuffer<std::size_t> Indices;
	RuntimeSupport::FBuffer<FRuntimeUtilityCommandReply> CommandReplies;
	RuntimeSupport::TUnique<FRuntimeUtilityCaptureState> Captures;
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
