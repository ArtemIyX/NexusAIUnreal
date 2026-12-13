#pragma once

#include "AIRuntime/RuntimeApi.h"
#include "AIRuntime/RuntimeTypes.h"
#include "AIRuntime/RuntimeAdmission.h"
#include "AIRuntime/RuntimeAgents.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

#include <atomic>
#include <cstddef>
#include <span>

namespace Nexus::AIRuntime
{
struct FInstanceState;
class FStageContext;
class FRuntimeBlackboardState;
class FRuntimeActionsState;
class FRuntimePlanningState;
class FRuntimeBlackboardBindings;

enum class EStageWorkClass : std::uint8_t
{
	Emergency,
	Engaged,
	Normal,
	Background
};
enum class EStageVisibility : std::uint8_t
{
	SameTick,
	PriorTickFeedback
};

// Metadata reads, execution and final release must be portable and thread-independent. No external client callbacks.
// A retained reference controls lifetime only; attached mutable state belongs exclusively to its runtime instance.
class NEXUSAIRUNTIME_API IRuntimeStage
{
public:
	virtual ~IRuntimeStage() noexcept = default;
	// Immutable after construction; includes object and owned buffer payload, excluding shared control and allocator metadata.
	[[nodiscard]] virtual std::uint64_t RetainedBytes() const noexcept = 0;

protected:
	IRuntimeStage() noexcept = default;

private:
	friend struct FInstanceState;
	friend class FRuntimeInstance;
	// Called only after committed attachment; must be allocation-free and cannot fail.
	virtual void ResetForInstance() noexcept = 0;
	virtual ERuntimeStatus Execute(FStageContext& Context) noexcept = 0;
	// Every return must leave work cancelled or safely detached with owned portable storage.
	// No allocation, external callbacks, borrowed execution views or client acknowledgment.
	virtual ERuntimeStatus StopForInstance() noexcept { return ERuntimeStatus::Ready; }
	std::atomic_uint64_t OwnerIdentity{0};
};

struct FStageDefinition
{
	std::uint64_t Id = 0;
	std::uint64_t OwnerKey = 0;
	std::uint64_t PeriodTicks = 1;
	std::uint32_t Cost = 1;
	std::int32_t Priority = 0;
	EStageWorkClass WorkClass = EStageWorkClass::Normal;
};

struct FStageRegistration
{
	FStageDefinition Definition;
	RuntimeSupport::TShared<IRuntimeStage> Stage;
};

struct FStageEdge
{
	std::uint64_t Producer = 0;
	std::uint64_t Consumer = 0;
	EStageVisibility Visibility = EStageVisibility::SameTick;
};

struct FStagePublication
{
	std::uint64_t Revision = 0;
	std::uint64_t Tick = 0;
	std::size_t ByteCount = 0;
	bool operator==(const FStagePublication&) const = default;
};

struct FStageReadView
{
	FStagePublication Publication;
	std::span<const std::byte> Bytes;
	std::uint64_t AgeTicks = 0;
};

struct FStageObservation
{
	std::uint64_t Id = 0;
	std::uint64_t EligibilityCount = 0;
	std::uint64_t ExecutionCount = 0;
	std::uint64_t DeferralCount = 0;
	std::uint64_t FailureCount = 0;
	std::uint64_t LastTick = 0;
	std::uint64_t FirstEligibleTick = 0;
	ERuntimeStatus LastStatus = ERuntimeStatus::Ready;
	ERuntimeStatus LastStopStatus = ERuntimeStatus::Ready;
	FStagePublication Publication;
	bool bWakePending = true;
	bool operator==(const FStageObservation&) const = default;
};

// Read views expire when Execute returns. Publish copies bytes and commits only after successful execution.
class NEXUSAIRUNTIME_API FStageContext
{
public:
	[[nodiscard]] std::uint64_t Tick() const noexcept { return CurrentTick; }
	[[nodiscard]] std::uint32_t RateNumerator() const noexcept;
	[[nodiscard]] std::uint32_t RateDenominator() const noexcept;
	[[nodiscard]] ERuntimeStatus Read(std::uint64_t Producer, FStageReadView& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus Publish(std::span<const std::byte> Bytes) noexcept;
	[[nodiscard]] std::span<const FRuntimeRequestView> Requests() const noexcept;
	// Moves one clone reserved before acceptance. The lifetime budget never replenishes on release or retry.
	[[nodiscard]] AITransport::ETransportStatus CloneInputSnapshot(FRuntimeRequestKey Key, AITransport::FSnapshotLease& Out) const noexcept;
	// Copies reply bytes and consumes Snapshot only on Ready. Failed execution discards intents and their owned leases.
	// Any rejected intent makes that execution fail, even if a later intent is valid.
	[[nodiscard]] ERuntimeStatus CompleteRequest(FRuntimeRequestKey Key, std::uint32_t Schema, std::span<const std::byte> Reply,
		AITransport::FSnapshotLease&& Snapshot = {},
		AITransport::ERequestOutcome Outcome = AITransport::ERequestOutcome::Completed) noexcept;

private:
	friend struct FInstanceState;
	friend class FUtilityAdapterStage;
	friend class FSpatialAdapterStage;
	friend class FStimulusAdapterStage;
	friend class FHearingAdapterStage;
	friend class FVisionAdapterStage;
	friend class FAttentionAdapterStage;
	friend class FBeliefsAdapterStage;
	friend class FBlackboardAdapterStage;
	friend class FActionsAdapterStage;
	friend class FPlanningAdapterStage;
	friend class FRuntimePlanningState;
	friend class FRuntimeBlackboardState;
	friend class FRuntimeActionsState;
	friend ERuntimeStatus ApplyRuntimeBlackboardProjections(FStageContext&, FRuntimeBlackboardState&, const RuntimeSupport::TShared<const FRuntimeBlackboardBindings>&) noexcept;
	[[nodiscard]] ERuntimeStatus PreflightSubject(FAgentRegistration Registration, FAgentLogicalKey& OutProposed, std::uint32_t& OutSlot) const noexcept;
	void CommitSubject(std::uint32_t Slot, FAgentRegistration Registration, FAgentLogicalKey& Out) noexcept;
	[[nodiscard]] ERuntimeStatus ValidateSubject(FAgentLogicalKey Key) const noexcept;
	[[nodiscard]] ERuntimeStatus RemoveSubject(FAgentLogicalKey Key) noexcept;
	[[nodiscard]] bool IsSourceConnected(FAgentSourceKey Source) const noexcept;
	FStageContext(FInstanceState& InState, std::size_t InStage, std::uint64_t InTick) noexcept
		: State(InState), StageIndex(InStage), CurrentTick(InTick) {}
	FInstanceState& State;
	std::size_t StageIndex;
	std::uint64_t CurrentTick;
};
}
