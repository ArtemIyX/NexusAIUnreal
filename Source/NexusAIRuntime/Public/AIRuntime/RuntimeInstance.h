#pragma once

#include "AIRuntime/RuntimeApi.h"
#include "AIRuntime/RuntimeConfig.h"
#include "AIRuntime/RuntimeStage.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

#include <atomic>

namespace Nexus::AITransport { class FEndpointRegistry; }

namespace Nexus::AIRuntime
{
struct FInstanceState;
class FRuntimeExecutionSession;

// Calls may come from any thread. Overlap returns Busy; a host must stop and join all callers before destruction.
class NEXUSAIRUNTIME_API FRuntimeInstance
{
public:
	FRuntimeInstance() noexcept;
	~FRuntimeInstance() noexcept;

	FRuntimeInstance(const FRuntimeInstance&) = delete;
	FRuntimeInstance& operator=(const FRuntimeInstance&) = delete;
	FRuntimeInstance(FRuntimeInstance&&) = delete;
	FRuntimeInstance& operator=(FRuntimeInstance&&) = delete;

	[[nodiscard]] static ERuntimeStatus Measure(const FRuntimeConfig& Config, FRuntimeCapacity& Out,
		std::span<const FStageRegistration> Stages = {}, std::span<const FStageEdge> Edges = {}) noexcept;
	[[nodiscard]] ERuntimeStatus Prepare(const FRuntimeConfig& Config, std::span<const FStageRegistration> Stages = {},
		std::span<const FStageEdge> Edges = {}) noexcept;
	[[nodiscard]] ERuntimeStatus Start(FRuntimeOwner& Out) noexcept;
	[[nodiscard]] ERuntimeStatus ValidateOwner(FRuntimeOwner Owner) const noexcept;
	[[nodiscard]] ERuntimeStatus Advance(FRuntimeOwner Owner, double DeltaSeconds, FRuntimeAdvanceResult& Out) noexcept;
	[[nodiscard]] ERuntimeStatus StepTicks(FRuntimeOwner Owner, std::uint64_t Count, FRuntimeAdvanceResult& Out) noexcept;
	// Ready means accepted advancement. Stage and scheduler failures are reported in Out without undoing completed ticks.
	[[nodiscard]] ERuntimeStatus WakeStage(FRuntimeOwner Owner, std::uint64_t Id) noexcept;
	[[nodiscard]] ERuntimeStatus SetStageBudget(FRuntimeOwner Owner, std::uint32_t Budget) noexcept;
	[[nodiscard]] ERuntimeStatus ReadStageObservation(FRuntimeOwner Owner, std::uint64_t Id, FStageObservation& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyStagePublication(FRuntimeOwner Owner, std::uint64_t Id,
		std::span<std::byte> Bytes, FStagePublication& Out) const noexcept;
	// Manual paused control transfer only. Caller relinquishes all raw control aliases on success.
	// Owned transport shuts down permanently at Stop; restart requires fresh Prepare. Legacy unowned restart is unchanged.
	[[nodiscard]] ERuntimeStatus AdoptEndpointRegistry(FRuntimeOwner Owner, RuntimeSupport::TUnique<AITransport::FEndpointRegistry>&& Registry) noexcept;
	[[nodiscard]] ERuntimeStatus AttachRequestServer(FRuntimeOwner Owner, AITransport::FRequestReader&& Reader,
		AITransport::FReplyWriter&& Writer) noexcept;
	[[nodiscard]] ERuntimeStatus DetachRequestServer(FRuntimeOwner Owner, std::uint64_t Source) noexcept;
	[[nodiscard]] ERuntimeStatus TryExtractAdmissionTrace(FRuntimeOwner Owner, std::uint64_t Source,
		FAdmissionTraceBuffers Buffers, FAdmissionTraceRecord& Out) noexcept;
	[[nodiscard]] ERuntimeStatus TryExtractAdmissionControl(FRuntimeOwner Owner, FAdmissionControlRecord& Out) noexcept;
	// Cold replay requires tick zero with no live bindings, matching stages and initial configuration.
	// Records and controls are copied transactionally and must cover a complete bounded Start-to-first-Stop
	// session, including ordered close/stop controls. History after a post-Stop restart is excluded.
	[[nodiscard]] ERuntimeStatus PrepareAdmissionReplay(FRuntimeOwner Owner, std::span<const FAdmissionReplayRecord> Records,
		std::span<const FAdmissionControlRecord> Controls = {}) noexcept;
	[[nodiscard]] ERuntimeStatus Pause(FRuntimeOwner Owner) noexcept;
	[[nodiscard]] ERuntimeStatus Resume(FRuntimeOwner Owner) noexcept;
	// Always finishes safe shutdown. Hook errors map to StageShutdownFailure; exact failures remain observable.
	[[nodiscard]] ERuntimeStatus Stop() noexcept;
	[[nodiscard]] ERuntimeStatus Reset() noexcept;
	[[nodiscard]] ERuntimeStatus TryObserve(FRuntimeObservation& Out) const noexcept;

private:
	friend class FRuntimeExecutionSession;
	[[nodiscard]] bool HasOwner(FRuntimeOwner Owner) const noexcept;
	[[nodiscard]] bool HasHistoryOwner(FRuntimeOwner Owner) const noexcept;
	[[nodiscard]] ERuntimeStatus ClaimHost(FRuntimeOwner Previous, FRuntimeOwner& Out, FRuntimeConfig& OutConfig) noexcept;
	[[nodiscard]] ERuntimeStatus ReleaseHost(FRuntimeOwner Owner) noexcept;
	[[nodiscard]] ERuntimeStatus StopOwned(FRuntimeOwner Owner) noexcept;
	[[nodiscard]] ERuntimeStatus ObserveOwned(FRuntimeOwner Owner, FRuntimeObservation& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyPublicationOwned(FRuntimeOwner Owner, std::uint64_t Id, std::span<std::byte> Bytes, FStagePublication& Out, bool bHost) const noexcept;

	RuntimeSupport::TUnique<FInstanceState> State;
	const std::uint64_t Identity;
	std::uint64_t Epoch = 0;
	ERuntimeLifecycle Lifecycle = ERuntimeLifecycle::Unprepared;
	std::atomic_uint64_t HostClaimEpoch{0};
	mutable std::atomic_flag Operation = ATOMIC_FLAG_INIT;
};
}
