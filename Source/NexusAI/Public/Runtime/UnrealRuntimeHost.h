#pragma once

#include "AIRuntime/RuntimeWorker.h"

namespace Nexus::AIRuntime
{
struct FUnrealRuntimeRunState;
namespace Tests { struct FUnrealRuntimeHostTestAccess; }

// Pure Core host. Management and final controller release require a non-worker thread;
// no game-thread binding. The worker never captures this controller or a world owner.
// Stop+Join retains exclusive portable history until Reset or final management release.
class NEXUSAI_API FUnrealRuntimeHost final
{
public:
	FUnrealRuntimeHost() noexcept = default;
	~FUnrealRuntimeHost() noexcept;
	FUnrealRuntimeHost(const FUnrealRuntimeHost&) = delete;
	FUnrealRuntimeHost& operator=(const FUnrealRuntimeHost&) = delete;
	[[nodiscard]] ERuntimeWorkerStatus Start(RuntimeSupport::TShared<FRuntimeInstance> Instance, FRuntimeOwner Previous,
		FRuntimeWorkerConfig Config = {}) noexcept;
	[[nodiscard]] ERuntimeWorkerStatus RequestPause() noexcept;
	[[nodiscard]] ERuntimeWorkerStatus RequestResume() noexcept;
	[[nodiscard]] ERuntimeWorkerStatus RequestStop() noexcept;
	[[nodiscard]] ERuntimeWorkerStatus Notify() noexcept;
	[[nodiscard]] ERuntimeWorkerStatus Join() noexcept;
	[[nodiscard]] ERuntimeWorkerStatus Reset() noexcept;
	[[nodiscard]] ERuntimeWorkerStatus TryObserve(FRuntimeWorkerObservation& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus ReadStageObservation(std::uint64_t Id, FStageObservation& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyStagePublication(std::uint64_t Id, std::span<std::byte> Bytes, FStagePublication& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus TryExtractAdmissionTrace(std::uint64_t Source, FAdmissionTraceBuffers Buffers, FAdmissionTraceRecord& Out) noexcept;
	[[nodiscard]] ERuntimeStatus TryExtractAdmissionControl(FAdmissionControlRecord& Out) noexcept;
	[[nodiscard]] ERuntimeStatus ReadUtilityReplaySetup(FUtilityReplaySetup& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyUtilityCatalogVisibility(std::span<FUtilityCatalogVisibility> Out, std::size_t& OutCount) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyUtilityCatalogRevision(std::uint32_t Index, std::span<std::byte> Bytes, FUtilityRevisionKey& OutKey, std::size_t& OutWritten) const noexcept;
private:
	friend struct Tests::FUnrealRuntimeHostTestAccess;
	[[nodiscard]] RuntimeSupport::TShared<FUnrealRuntimeRunState> PinState() const noexcept;
	RuntimeSupport::TShared<FUnrealRuntimeRunState> State;
	mutable std::atomic_flag ControllerGate = ATOMIC_FLAG_INIT;
	mutable std::atomic_flag ReferenceGate = ATOMIC_FLAG_INIT;
};
}
