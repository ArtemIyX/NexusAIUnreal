#pragma once

#include "AIRuntime/RuntimeConditionBundleCatalog.h"
#include "AIRuntime/RuntimePerceptionReplay.h"

#include "AIRuntime/RuntimeExecutionSession.h"
#include "AIRuntime/RuntimeWorkerTypes.h"

namespace Nexus::AIRuntime
{
struct FRuntimeWorkerConfig
{
	bool bResumeOnStart = true;
};

struct FRuntimeHostControls
{
	bool bStop = false;
	std::optional<bool> bPaused;
};

enum class ERuntimeHostDecision : std::uint8_t
{
	WaitUntil,
	PausedWait,
	Stopped,
	Fault
};

struct FRuntimeHostDecision
{
	ERuntimeHostDecision Kind = ERuntimeHostDecision::PausedWait;
	std::uint64_t DeadlineNanoseconds = 0;
	bool bAdvanced = false;
	FRuntimeAdvanceResult Advance;
	ERuntimeStatus RuntimeStatus = ERuntimeStatus::Ready;
	ERuntimeWorkerStatus Status = ERuntimeWorkerStatus::Ready;
};

// Owner-local value-driven loop, shared by native and custom hosts. Poll never reads a native clock.
// First active Poll establishes the epoch. Notifications alone never advance time or admit requests.
class NEXUSAIRUNTIME_API FRuntimeHostLoop final
{
public:
	FRuntimeHostLoop() noexcept = default;
	FRuntimeHostLoop(FRuntimeHostLoop&&) noexcept = default;
	FRuntimeHostLoop& operator=(FRuntimeHostLoop&&) noexcept = default;
	FRuntimeHostLoop(const FRuntimeHostLoop&) = delete;
	FRuntimeHostLoop& operator=(const FRuntimeHostLoop&) = delete;
	[[nodiscard]] ERuntimeWorkerStatus Start(RuntimeSupport::TShared<FRuntimeInstance> Instance, FRuntimeOwner Previous,
		FRuntimeWorkerConfig Config = {}, bool bResumeAtClaim = false) noexcept;
	[[nodiscard]] ERuntimeWorkerStatus Poll(std::uint64_t NowNanoseconds, FRuntimeHostControls Controls, FRuntimeHostDecision& Out) noexcept;
	[[nodiscard]] ERuntimeStatus StepTicks(std::uint64_t Count, FRuntimeAdvanceResult& Out) noexcept
	{ return Session.StepTicks(Count, Out); }
	[[nodiscard]] ERuntimeStatus Stop() noexcept;
	[[nodiscard]] ERuntimeStatus Release() noexcept;
	[[nodiscard]] ERuntimeStatus TryObserve(FRuntimeObservation& Out) const noexcept { return Session.TryObserve(Out); }
	[[nodiscard]] ERuntimeStatus ReadStageObservation(std::uint64_t Id, FStageObservation& Out) const noexcept { return Session.ReadStageObservation(Id, Out); }
	[[nodiscard]] ERuntimeStatus CopyStagePublication(std::uint64_t Id, std::span<std::byte> Bytes, FStagePublication& Out) const noexcept
	{ return Session.CopyStagePublication(Id, Bytes, Out); }
	[[nodiscard]] ERuntimeStatus ReadUtilityReplaySetup(FUtilityReplaySetup& Out) const noexcept
	{ return Session.ReadUtilityReplaySetup(Out); }
	[[nodiscard]] ERuntimeStatus CopyUtilityCatalogVisibility(std::span<FUtilityCatalogVisibility> Out, std::size_t& OutCount) const noexcept
	{ return Session.CopyUtilityCatalogVisibility(Out, OutCount); }
	[[nodiscard]] ERuntimeStatus CopyUtilityCatalogRevision(std::uint32_t Index, std::span<std::byte> Bytes, FUtilityRevisionKey& OutKey, std::size_t& OutWritten) const noexcept
	{ return Session.CopyUtilityCatalogRevision(Index, Bytes, OutKey, OutWritten); }
	[[nodiscard]] ERuntimeStatus TryExtractAdmissionTrace(std::uint64_t Source, FAdmissionTraceBuffers Buffers, FAdmissionTraceRecord& Out) noexcept
	{ return Session.TryExtractAdmissionTrace(Source, Buffers, Out); }
	[[nodiscard]] ERuntimeStatus TryExtractAdmissionControl(FAdmissionControlRecord& Out) noexcept { return Session.TryExtractAdmissionControl(Out); }
	[[nodiscard]] ERuntimeStatus BeginRuntimeRecording() noexcept
	{ return Session.BeginRuntimeRecording(); }
	[[nodiscard]] ERuntimeStatus ReadRuntimeReplaySetup(FRuntimeReplaySetup& Out) const noexcept
	{ return Session.ReadRuntimeReplaySetup(Out); }
	[[nodiscard]] ERuntimeStatus PrepareRuntimeReplay(const FRuntimeReplaySetup& Setup, const FRuntimeReplayInputsView& Inputs) noexcept
	{ return Session.PrepareRuntimeReplay(Setup, Inputs); }
	[[nodiscard]] ERuntimeStatus AcquirePlanningProgramPublisher(FPlanningProgramPublisher& Out) noexcept
	{ return Session.AcquirePlanningProgramPublisher(Out); }
	[[nodiscard]] ERuntimeStatus CopyPlanningProgramRevision(std::uint32_t Index, std::span<std::byte> Bytes, FRuntimePlanningProgramKey& OutKey, std::size_t& OutWritten) const noexcept
	{ return Session.CopyPlanningProgramRevision(Index, Bytes, OutKey, OutWritten); }
	[[nodiscard]] ERuntimeStatus CopyPlanningProgramVisibility(std::span<FPlanningProgramVisibility> Values, std::size_t& OutCount) const noexcept
	{ return Session.CopyPlanningProgramVisibility(Values, OutCount); }
	[[nodiscard]] ERuntimeStatus CopyPlans(std::span<FRuntimePlanningPlanValue> Values, std::size_t& OutCount) const noexcept
	{ return Session.CopyPlans(Values, OutCount); }
	[[nodiscard]] ERuntimeStatus AcquireHfsmProgramPublisher(FHfsmProgramPublisher& Out) noexcept
	{ return Session.AcquireHfsmProgramPublisher(Out); }
	[[nodiscard]] ERuntimeStatus CopyHfsmProgramRevision(std::uint32_t Index, std::span<std::byte> Bytes, FRuntimeHfsmProgramKey& OutKey, std::size_t& OutWritten) const noexcept
	{ return Session.CopyHfsmProgramRevision(Index, Bytes, OutKey, OutWritten); }
	[[nodiscard]] ERuntimeStatus CopyHfsmProgramVisibility(std::span<FHfsmProgramVisibility> Values, std::size_t& OutCount) const noexcept
	{ return Session.CopyHfsmProgramVisibility(Values, OutCount); }
	[[nodiscard]] ERuntimeStatus CopyActionIntentionJournal(std::span<FRuntimeActionIntention> Values, std::size_t& OutCount) const noexcept
	{ return Session.CopyActionIntentionJournal(Values, OutCount); }
	[[nodiscard]] ERuntimeStatus AcquireConditionBundlePublisher(FConditionBundlePublisher& Out) noexcept
	{ return Session.AcquireConditionBundlePublisher(Out); }
	[[nodiscard]] ERuntimeStatus CopyConditionBundleRevision(std::uint32_t Index, std::span<std::byte> Bytes, ConditionVM::FConditionBundleKey& OutKey, std::size_t& OutWritten) const noexcept
	{ return Session.CopyConditionBundleRevision(Index, Bytes, OutKey, OutWritten); }
	[[nodiscard]] ERuntimeStatus CopyConditionBundleVisibility(std::span<FConditionBundleVisibility> Values, std::size_t& OutCount) const noexcept
	{ return Session.CopyConditionBundleVisibility(Values, OutCount); }
	[[nodiscard]] ERuntimeStatus AcquireBeliefNavigationPublisher(FBeliefNavigationPublisher& Out) noexcept
	{ return Session.AcquireBeliefNavigationPublisher(Out); }
	[[nodiscard]] ERuntimeStatus CopyPerceptionNavigationRevision(std::uint32_t Index, std::span<std::byte> Bytes, Beliefs::FBeliefNavigationKey& OutKey, std::size_t& OutWritten) const noexcept
	{ return Session.CopyPerceptionNavigationRevision(Index, Bytes, OutKey, OutWritten); }
	[[nodiscard]] ERuntimeStatus CopyPerceptionNavigationVisibility(std::span<FBeliefNavigationVisibility> Values, std::size_t& OutCount) const noexcept
	{ return Session.CopyPerceptionNavigationVisibility(Values, OutCount); }
	[[nodiscard]] ERuntimeStatus AcquireFoliagePublisher(FRuntimeFoliagePublisher& Out) noexcept
	{ return Session.AcquireFoliagePublisher(Out); }
	[[nodiscard]] ERuntimeStatus ReadPerceptionReplaySetup(FPerceptionReplaySetup& Out) const noexcept
	{ return Session.ReadPerceptionReplaySetup(Out); }
	[[nodiscard]] ERuntimeStatus CopyPerceptionScene(std::uint32_t Index, std::span<std::byte> Bytes, FRuntimeFoliageKey& OutKey, std::size_t& OutWritten) const noexcept
	{ return Session.CopyPerceptionScene(Index, Bytes, OutKey, OutWritten); }
	[[nodiscard]] ERuntimeStatus CopyPerceptionSceneVisibility(std::span<FFoliageSceneVisibility> Values, std::size_t& OutCount) const noexcept
	{ return Session.CopyPerceptionSceneVisibility(Values, OutCount); }
	[[nodiscard]] ERuntimeStatus CopyPerceptionVisionDispatch(std::uint32_t Index, std::span<std::byte> Bytes, FVisionDispatchRecord& Out, std::size_t& OutWritten) const noexcept
	{ return Session.CopyPerceptionVisionDispatch(Index, Bytes, Out, OutWritten); }
	[[nodiscard]] ERuntimeStatus AcquireSpatialSourcePublisher(FSpatialSourcePublisher& Out) noexcept
	{ return Session.AcquireSpatialSourcePublisher(Out); }
	[[nodiscard]] ERuntimeStatus AcquireSpatialExposurePublisher(FSpatialExposurePublisher& Out) noexcept
	{ return Session.AcquireSpatialExposurePublisher(Out); }
	[[nodiscard]] ERuntimeStatus CopySpatialExposureRevision(std::uint32_t Index, std::span<std::byte> Bytes, FSpatialExposureKey& OutKey, std::size_t& OutWritten, std::uint32_t* OutStorageOrdinal = nullptr) const noexcept
	{ return Session.CopySpatialExposureRevision(Index, Bytes, OutKey, OutWritten, OutStorageOrdinal); }
	[[nodiscard]] ERuntimeStatus ReadSpatialReplaySetup(FSpatialReplaySetup& Out) const noexcept
	{ return Session.ReadSpatialReplaySetup(Out); }
	[[nodiscard]] ERuntimeStatus CopySpatialSourceRevision(std::uint32_t Index, std::span<std::byte> Bytes, FSpatialSourceKey& OutKey, std::size_t& OutWritten) const noexcept
	{ return Session.CopySpatialSourceRevision(Index, Bytes, OutKey, OutWritten); }
	[[nodiscard]] ERuntimeStatus CopySpatialSourceVisibility(std::span<FSpatialSourceVisibility> Values, std::size_t& OutCount) const noexcept
	{ return Session.CopySpatialSourceVisibility(Values, OutCount); }
	[[nodiscard]] ERuntimeStatus CopySpatialDispatch(std::uint32_t Index, std::span<std::byte> Bytes, FSpatialDispatchRecord& Out, std::size_t& OutWritten) const noexcept
	{ return Session.CopySpatialDispatch(Index, Bytes, Out, OutWritten); }
	[[nodiscard]] ERuntimeStatus ReadSpatialServiceDiagnostics(FSpatialServiceDiagnostics& Out) const noexcept
	{ return Session.ReadSpatialServiceDiagnostics(Out); }
	[[nodiscard]] bool IsValid() const noexcept { return Session.IsValid(); }
private:
	[[nodiscard]] bool Deadline(std::uint64_t Index, std::uint64_t& Out) const noexcept;
	[[nodiscard]] bool NextDeadline(std::uint64_t Now, std::uint64_t& Out) const noexcept;
	[[nodiscard]] ERuntimeWorkerStatus Fault(ERuntimeWorkerStatus Status, ERuntimeStatus RuntimeStatus, FRuntimeHostDecision& Out) noexcept;
	FRuntimeExecutionSession Session;
	std::uint64_t Epoch = 0;
	std::uint64_t LastAdvance = 0;
	std::uint64_t LastPoll = 0;
	std::uint64_t Next = 0;
	std::uint32_t Numerator = 70;
	std::uint32_t Denominator = 1;
	bool bHavePoll = false;
	bool bActiveEpoch = false;
	bool bPaused = true;
	bool bDesiredPaused = false;
	bool bStopped = false;
};
}
