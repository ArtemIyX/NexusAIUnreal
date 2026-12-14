#pragma once

#include "AIRuntime/RuntimeConditionBundleCatalog.h"
#include "AIRuntime/RuntimePerceptionReplay.h"

#include "AIRuntime/RuntimeHostLoop.h"

namespace Nexus::AIRuntime
{
struct FRuntimeWorkerState;
namespace Tests { struct FRuntimeWorkerTestAccess; }
struct FRuntimeWorkerObservation
{
	FRuntimeObservation Runtime;
	FRuntimeHostDecision LastDecision;
	ERuntimeWorkerStatus Status = ERuntimeWorkerStatus::Ready;
	bool bJoined = false;
};

// Supported native adapters: Windows and Linux; Linux requires independent platform verification.
// Control calls may overlap. Stop signaling never waits for the controller gate held across Join.
// Stop+Join retains exclusive instance ownership for readout; Reset explicitly releases that claim.
// Destruction requires quiescent controller callers. No external client acknowledgment is required.
// Cleanup retains context and retries native join failures until actual exit; a permanent OS join error
// can therefore block cleanup. Public Join reports its error and retains ownership for explicit retry.
class NEXUSAIRUNTIME_API FRuntimeWorker final
{
public:
	FRuntimeWorker() noexcept = default;
	~FRuntimeWorker() noexcept;
	FRuntimeWorker(const FRuntimeWorker&) = delete;
	FRuntimeWorker& operator=(const FRuntimeWorker&) = delete;
	// Requires paused manual ownership, except already-stopped recorded Stop0 readout.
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
	[[nodiscard]] ERuntimeStatus BeginRuntimeRecording() noexcept;
	[[nodiscard]] ERuntimeStatus ReadRuntimeReplaySetup(FRuntimeReplaySetup& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus PrepareRuntimeReplay(const FRuntimeReplaySetup& Setup, const FRuntimeReplayInputsView& Inputs) noexcept;
	[[nodiscard]] ERuntimeStatus AcquirePlanningProgramPublisher(FPlanningProgramPublisher& Out) noexcept;
	[[nodiscard]] ERuntimeStatus CopyPlanningProgramRevision(std::uint32_t Index, std::span<std::byte> Bytes, FRuntimePlanningProgramKey& OutKey, std::size_t& OutWritten) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyPlanningProgramVisibility(std::span<FPlanningProgramVisibility> Values, std::size_t& OutCount) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyPlans(std::span<FRuntimePlanningPlanValue> Values, std::size_t& OutCount) const noexcept;
	[[nodiscard]] ERuntimeStatus AcquireHfsmProgramPublisher(FHfsmProgramPublisher& Out) noexcept;
	[[nodiscard]] ERuntimeStatus CopyHfsmProgramRevision(std::uint32_t Index, std::span<std::byte> Bytes, FRuntimeHfsmProgramKey& OutKey, std::size_t& OutWritten) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyHfsmProgramVisibility(std::span<FHfsmProgramVisibility> Values, std::size_t& OutCount) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyActionIntentionJournal(std::span<FRuntimeActionIntention> Values, std::size_t& OutCount) const noexcept;
	[[nodiscard]] ERuntimeStatus AcquireConditionBundlePublisher(FConditionBundlePublisher& Out) noexcept;
	[[nodiscard]] ERuntimeStatus CopyConditionBundleRevision(std::uint32_t Index, std::span<std::byte> Bytes, ConditionVM::FConditionBundleKey& OutKey, std::size_t& OutWritten) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyConditionBundleVisibility(std::span<FConditionBundleVisibility> Values, std::size_t& OutCount) const noexcept;
	[[nodiscard]] ERuntimeStatus AcquireBeliefNavigationPublisher(FBeliefNavigationPublisher& Out) noexcept;
	[[nodiscard]] ERuntimeStatus CopyPerceptionNavigationRevision(std::uint32_t Index, std::span<std::byte> Bytes, Beliefs::FBeliefNavigationKey& OutKey, std::size_t& OutWritten) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyPerceptionNavigationVisibility(std::span<FBeliefNavigationVisibility> Values, std::size_t& OutCount) const noexcept;
	[[nodiscard]] ERuntimeStatus AcquireFoliagePublisher(FRuntimeFoliagePublisher& Out) noexcept;
	[[nodiscard]] ERuntimeStatus ReadPerceptionReplaySetup(FPerceptionReplaySetup& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyPerceptionScene(std::uint32_t Index, std::span<std::byte> Bytes, FRuntimeFoliageKey& OutKey, std::size_t& OutWritten) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyPerceptionSceneVisibility(std::span<FFoliageSceneVisibility> Values, std::size_t& OutCount) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyPerceptionVisionDispatch(std::uint32_t Index, std::span<std::byte> Bytes, FVisionDispatchRecord& Out, std::size_t& OutWritten) const noexcept;
	[[nodiscard]] ERuntimeStatus AcquireSpatialSourcePublisher(FSpatialSourcePublisher& Out) noexcept;
	[[nodiscard]] ERuntimeStatus AcquireSpatialExposurePublisher(FSpatialExposurePublisher& Out) noexcept;
	[[nodiscard]] ERuntimeStatus CopySpatialExposureRevision(std::uint32_t Index, std::span<std::byte> Bytes, FSpatialExposureKey& OutKey, std::size_t& OutWritten, std::uint32_t* OutStorageOrdinal = nullptr) const noexcept;
	[[nodiscard]] ERuntimeStatus ReadSpatialReplaySetup(FSpatialReplaySetup& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus CopySpatialSourceRevision(std::uint32_t Index, std::span<std::byte> Bytes, FSpatialSourceKey& OutKey, std::size_t& OutWritten) const noexcept;
	[[nodiscard]] ERuntimeStatus CopySpatialSourceVisibility(std::span<FSpatialSourceVisibility> Values, std::size_t& OutCount) const noexcept;
	[[nodiscard]] ERuntimeStatus CopySpatialDispatch(std::uint32_t Index, std::span<std::byte> Bytes, FSpatialDispatchRecord& Out, std::size_t& OutWritten) const noexcept;
private:
	friend struct Tests::FRuntimeWorkerTestAccess;
	[[nodiscard]] RuntimeSupport::TShared<FRuntimeWorkerState> PinState() const noexcept;
	RuntimeSupport::TShared<FRuntimeWorkerState> State;
	mutable std::atomic_flag ControllerGate = ATOMIC_FLAG_INIT;
	mutable std::atomic_flag ReferenceGate = ATOMIC_FLAG_INIT;
};
}
