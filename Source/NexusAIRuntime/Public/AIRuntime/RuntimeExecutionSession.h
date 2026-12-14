#pragma once

#include "AIRuntime/RuntimeConditionBundleCatalog.h"
#include "AIRuntime/RuntimePerceptionReplay.h"

#include "AIRuntime/RuntimeInstance.h"

namespace Nexus::AIRuntime
{
// A serialized host owns this session. Release requires stopped execution and quiescent session callers.
// Ownership remains exclusive through stopped history readout; no runnable manual token escapes.
class NEXUSAIRUNTIME_API FRuntimeExecutionSession final
{
public:
	FRuntimeExecutionSession() noexcept = default;
	~FRuntimeExecutionSession() noexcept;
	FRuntimeExecutionSession(FRuntimeExecutionSession&& Other) noexcept;
	FRuntimeExecutionSession& operator=(FRuntimeExecutionSession&& Other) noexcept;
	FRuntimeExecutionSession(const FRuntimeExecutionSession&) = delete;
	FRuntimeExecutionSession& operator=(const FRuntimeExecutionSession&) = delete;
	// Running transfer requires Pause. Optional resume commits atomically with the claim.
	// Matching recorded Stop0 history remains stopped and may transfer unpaused.
	[[nodiscard]] static ERuntimeStatus Claim(RuntimeSupport::TShared<FRuntimeInstance> Instance, FRuntimeOwner Previous,
		FRuntimeExecutionSession& Out, bool bResumeAtClaim = false) noexcept;
	// Host-only replay policy clips elapsed catch-up at recorded Stop and reports unused tail separately.
	// Manual FRuntimeInstance::Advance keeps strict crossing rejection.
	[[nodiscard]] ERuntimeStatus Advance(double DeltaSeconds, FRuntimeAdvanceResult& Out) noexcept;
	// Explicit owner tools share the ordinary clock and replay boundaries.
	[[nodiscard]] ERuntimeStatus StepTicks(std::uint64_t Count, FRuntimeAdvanceResult& Out) noexcept;
	[[nodiscard]] ERuntimeStatus ReadSpatialServiceDiagnostics(FSpatialServiceDiagnostics& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus Pause() noexcept;
	[[nodiscard]] ERuntimeStatus Resume() noexcept;
	[[nodiscard]] ERuntimeStatus Stop() noexcept;
	[[nodiscard]] ERuntimeStatus Release() noexcept;
	[[nodiscard]] ERuntimeStatus TryObserve(FRuntimeObservation& Out) const noexcept;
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
	[[nodiscard]] bool IsValid() const noexcept { return static_cast<bool>(Instance); }
private:
	friend class FRuntimeHostLoop;
	void Close() noexcept;
	RuntimeSupport::TShared<FRuntimeInstance> Instance;
	FRuntimeOwner Owner;
	FRuntimeConfig InitialConfig;
};
}
