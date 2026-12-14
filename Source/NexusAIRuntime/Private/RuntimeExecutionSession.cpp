#include "AIRuntime/RuntimeExecutionSession.h"

#include <thread>
#include <utility>

namespace Nexus::AIRuntime
{
FRuntimeExecutionSession::~FRuntimeExecutionSession() noexcept { Close(); }
FRuntimeExecutionSession::FRuntimeExecutionSession(FRuntimeExecutionSession&& Other) noexcept
	: Instance(std::move(Other.Instance)), Owner(Other.Owner), InitialConfig(Other.InitialConfig) {}
FRuntimeExecutionSession& FRuntimeExecutionSession::operator=(FRuntimeExecutionSession&& Other) noexcept
{
	if (this != &Other) { Close(); Instance = std::move(Other.Instance); Owner = Other.Owner; InitialConfig = Other.InitialConfig; }
	return *this;
}
void FRuntimeExecutionSession::Close() noexcept
{
	if (!Instance) { return; }
	while (Stop() == ERuntimeStatus::Busy) { std::this_thread::yield(); }
	while (Release() == ERuntimeStatus::Busy) { std::this_thread::yield(); }
}
ERuntimeStatus FRuntimeExecutionSession::Claim(RuntimeSupport::TShared<FRuntimeInstance> InInstance,
	FRuntimeOwner Previous, FRuntimeExecutionSession& Out, bool bResumeAtClaim) noexcept
{
	if (!InInstance) { return ERuntimeStatus::NotPrepared; }
	if (Out.IsValid()) { return ERuntimeStatus::InvalidTransition; }
	FRuntimeOwner Owner;
	FRuntimeConfig Config;
	const ERuntimeStatus Status = InInstance->ClaimHost(Previous, Owner, Config, bResumeAtClaim);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	Out.Instance = std::move(InInstance);
	Out.Owner = Owner;
	Out.InitialConfig = Config;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeExecutionSession::Advance(double Delta, FRuntimeAdvanceResult& Out) noexcept
{
	return Instance ? Instance->Advance(Owner, Delta, Out) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::StepTicks(std::uint64_t Count, FRuntimeAdvanceResult& Out) noexcept
{
	return Instance ? Instance->StepTicks(Owner, Count, Out) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::ReadSpatialServiceDiagnostics(FSpatialServiceDiagnostics& Out) const noexcept
{
	return Instance ? Instance->ReadSpatialServiceDiagnostics(Owner, Out) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::Pause() noexcept { return Instance ? Instance->Pause(Owner) : ERuntimeStatus::NotPrepared; }
ERuntimeStatus FRuntimeExecutionSession::Resume() noexcept { return Instance ? Instance->Resume(Owner) : ERuntimeStatus::NotPrepared; }
ERuntimeStatus FRuntimeExecutionSession::Stop() noexcept { return Instance ? Instance->StopOwned(Owner) : ERuntimeStatus::NotPrepared; }
ERuntimeStatus FRuntimeExecutionSession::Release() noexcept
{
	if (!Instance) { return ERuntimeStatus::Ready; }
	const ERuntimeStatus Status = Instance->ReleaseHost(Owner);
	if (Status == ERuntimeStatus::Ready)
	{
		// Clearing the claim is the final instance mutation. A new manual owner may already be running.
		Instance.reset();
		Owner = {};
	}
	return Status;
}
ERuntimeStatus FRuntimeExecutionSession::TryObserve(FRuntimeObservation& Out) const noexcept
{
	return Instance ? Instance->ObserveOwned(Owner, Out) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::ReadStageObservation(std::uint64_t Id, FStageObservation& Out) const noexcept
{
	return Instance ? Instance->ReadStageObservation(Owner, Id, Out) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::CopyStagePublication(std::uint64_t Id, std::span<std::byte> Bytes, FStagePublication& Out) const noexcept
{
	return Instance ? Instance->CopyPublicationOwned(Owner, Id, Bytes, Out, true) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::ReadUtilityReplaySetup(FUtilityReplaySetup& Out) const noexcept
{
	return Instance ? Instance->ReadUtilityReplaySetup(Owner, Out) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::CopyUtilityCatalogVisibility(std::span<FUtilityCatalogVisibility> Out, std::size_t& OutCount) const noexcept
{
	return Instance ? Instance->CopyUtilityCatalogVisibility(Owner, Out, OutCount) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::CopyUtilityCatalogRevision(std::uint32_t Index, std::span<std::byte> Bytes, FUtilityRevisionKey& OutKey, std::size_t& OutWritten) const noexcept
{
	return Instance ? Instance->CopyUtilityCatalogRevision(Owner, Index, Bytes, OutKey, OutWritten) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::TryExtractAdmissionTrace(std::uint64_t Source, FAdmissionTraceBuffers Buffers, FAdmissionTraceRecord& Out) noexcept
{
	return Instance ? Instance->TryExtractAdmissionTrace(Owner, Source, Buffers, Out) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::TryExtractAdmissionControl(FAdmissionControlRecord& Out) noexcept
{
	return Instance ? Instance->TryExtractAdmissionControl(Owner, Out) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::BeginRuntimeRecording() noexcept
{
	return Instance ? Instance->BeginRuntimeRecording(Owner) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::ReadRuntimeReplaySetup(FRuntimeReplaySetup& Out) const noexcept
{
	return Instance ? Instance->ReadRuntimeReplaySetup(Owner, Out) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::PrepareRuntimeReplay(const FRuntimeReplaySetup& Setup, const FRuntimeReplayInputsView& Inputs) noexcept
{
	return Instance ? Instance->PrepareRuntimeReplay(Owner, Setup, Inputs) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::AcquirePlanningProgramPublisher(FPlanningProgramPublisher& Out) noexcept
{
	return Instance ? Instance->AcquirePlanningProgramPublisher(Owner, Out) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::CopyPlanningProgramRevision(std::uint32_t Index, std::span<std::byte> Bytes, FRuntimePlanningProgramKey& OutKey, std::size_t& OutWritten) const noexcept
{
	return Instance ? Instance->CopyPlanningProgramRevision(Owner, Index, Bytes, OutKey, OutWritten) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::CopyPlanningProgramVisibility(std::span<FPlanningProgramVisibility> Values, std::size_t& OutCount) const noexcept
{
	return Instance ? Instance->CopyPlanningProgramVisibility(Owner, Values, OutCount) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::CopyPlans(std::span<FRuntimePlanningPlanValue> Values, std::size_t& OutCount) const noexcept
{
	return Instance ? Instance->CopyPlans(Owner, Values, OutCount) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::AcquireHfsmProgramPublisher(FHfsmProgramPublisher& Out) noexcept
{
	return Instance ? Instance->AcquireHfsmProgramPublisher(Owner, Out) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::CopyHfsmProgramRevision(std::uint32_t Index, std::span<std::byte> Bytes, FRuntimeHfsmProgramKey& OutKey, std::size_t& OutWritten) const noexcept
{
	return Instance ? Instance->CopyHfsmProgramRevision(Owner, Index, Bytes, OutKey, OutWritten) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::CopyHfsmProgramVisibility(std::span<FHfsmProgramVisibility> Values, std::size_t& OutCount) const noexcept
{
	return Instance ? Instance->CopyHfsmProgramVisibility(Owner, Values, OutCount) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::CopyActionIntentionJournal(std::span<FRuntimeActionIntention> Values, std::size_t& OutCount) const noexcept
{
	return Instance ? Instance->CopyActionIntentionJournal(Owner, Values, OutCount) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::AcquireConditionBundlePublisher(FConditionBundlePublisher& Out) noexcept
{
	return Instance ? Instance->AcquireConditionBundlePublisher(Owner, Out) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::CopyConditionBundleRevision(std::uint32_t Index, std::span<std::byte> Bytes, ConditionVM::FConditionBundleKey& OutKey, std::size_t& OutWritten) const noexcept
{
	return Instance ? Instance->CopyConditionBundleRevision(Owner, Index, Bytes, OutKey, OutWritten) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::CopyConditionBundleVisibility(std::span<FConditionBundleVisibility> Values, std::size_t& OutCount) const noexcept
{
	return Instance ? Instance->CopyConditionBundleVisibility(Owner, Values, OutCount) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::AcquireBeliefNavigationPublisher(FBeliefNavigationPublisher& Out) noexcept
{
	return Instance ? Instance->AcquireBeliefNavigationPublisher(Owner, Out) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::CopyPerceptionNavigationRevision(std::uint32_t Index, std::span<std::byte> Bytes, Beliefs::FBeliefNavigationKey& OutKey, std::size_t& OutWritten) const noexcept
{
	return Instance ? Instance->CopyPerceptionNavigationRevision(Owner, Index, Bytes, OutKey, OutWritten) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::CopyPerceptionNavigationVisibility(std::span<FBeliefNavigationVisibility> Values, std::size_t& OutCount) const noexcept
{
	return Instance ? Instance->CopyPerceptionNavigationVisibility(Owner, Values, OutCount) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::AcquireFoliagePublisher(FRuntimeFoliagePublisher& Out) noexcept
{
	return Instance ? Instance->AcquireFoliagePublisher(Owner, Out) : ERuntimeStatus::NotPrepared;
}

ERuntimeStatus FRuntimeExecutionSession::ReadPerceptionReplaySetup(FPerceptionReplaySetup& Out) const noexcept
{
	return Instance ? Instance->ReadPerceptionReplaySetup(Owner, Out) : ERuntimeStatus::NotPrepared;
}

ERuntimeStatus FRuntimeExecutionSession::CopyPerceptionScene(std::uint32_t Index, std::span<std::byte> Bytes, FRuntimeFoliageKey& OutKey, std::size_t& OutWritten) const noexcept
{
	return Instance ? Instance->CopyPerceptionScene(Owner, Index, Bytes, OutKey, OutWritten) : ERuntimeStatus::NotPrepared;
}

ERuntimeStatus FRuntimeExecutionSession::CopyPerceptionSceneVisibility(std::span<FFoliageSceneVisibility> Values, std::size_t& OutCount) const noexcept
{
	return Instance ? Instance->CopyPerceptionSceneVisibility(Owner, Values, OutCount) : ERuntimeStatus::NotPrepared;
}

ERuntimeStatus FRuntimeExecutionSession::CopyPerceptionVisionDispatch(std::uint32_t Index, std::span<std::byte> Bytes, FVisionDispatchRecord& Out, std::size_t& OutWritten) const noexcept
{
	return Instance ? Instance->CopyPerceptionVisionDispatch(Owner, Index, Bytes, Out, OutWritten) : ERuntimeStatus::NotPrepared;
}

ERuntimeStatus FRuntimeExecutionSession::AcquireSpatialSourcePublisher(FSpatialSourcePublisher& Out) noexcept
{
	return Instance ? Instance->AcquireSpatialSourcePublisher(Owner, Out) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::AcquireSpatialExposurePublisher(FSpatialExposurePublisher& Out) noexcept
{
	return Instance ? Instance->AcquireSpatialExposurePublisher(Owner, Out) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::CopySpatialExposureRevision(std::uint32_t Index, std::span<std::byte> Bytes, FSpatialExposureKey& OutKey, std::size_t& OutWritten, std::uint32_t* OutStorageOrdinal) const noexcept
{
	return Instance ? Instance->CopySpatialExposureRevision(Owner, Index, Bytes, OutKey, OutWritten, OutStorageOrdinal) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::ReadSpatialReplaySetup(FSpatialReplaySetup& Out) const noexcept
{
	return Instance ? Instance->ReadSpatialReplaySetup(Owner, Out) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::CopySpatialSourceRevision(std::uint32_t Index, std::span<std::byte> Bytes, FSpatialSourceKey& OutKey, std::size_t& OutWritten) const noexcept
{
	return Instance ? Instance->CopySpatialSourceRevision(Owner, Index, Bytes, OutKey, OutWritten) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::CopySpatialSourceVisibility(std::span<FSpatialSourceVisibility> Values, std::size_t& OutCount) const noexcept
{
	return Instance ? Instance->CopySpatialSourceVisibility(Owner, Values, OutCount) : ERuntimeStatus::NotPrepared;
}
ERuntimeStatus FRuntimeExecutionSession::CopySpatialDispatch(std::uint32_t Index, std::span<std::byte> Bytes, FSpatialDispatchRecord& Out, std::size_t& OutWritten) const noexcept
{
	return Instance ? Instance->CopySpatialDispatch(Owner, Index, Bytes, Out, OutWritten) : ERuntimeStatus::NotPrepared;
}
}
