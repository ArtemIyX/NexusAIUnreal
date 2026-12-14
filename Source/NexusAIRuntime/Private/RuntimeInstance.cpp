#include "AIRuntime/RuntimeInstance.h"
#include "RuntimeInstanceState.h"
#include "RuntimeReplayOutput.h"
#include "NexusRuntimeSupport/ScopedFloatingPointEnvironment.h"
#include "NexusRuntimeSupport/NexusDiagnostics.h"

#include <algorithm>
#include <cstddef>
#include <limits>

namespace Nexus::AIRuntime
{
namespace
{
std::atomic_uint64_t NextInstanceIdentity{1};

[[nodiscard]] std::uint64_t AcquireInstanceIdentity() noexcept
{
	std::uint64_t Candidate = NextInstanceIdentity.load(std::memory_order_relaxed);
	while (Candidate != std::numeric_limits<std::uint64_t>::max())
	{
		if (NextInstanceIdentity.compare_exchange_weak(Candidate, Candidate + 1, std::memory_order_relaxed))
		{
			return Candidate;
		}
	}
	return 0;
}

class FInstanceOperation
{
public:
	explicit FInstanceOperation(std::atomic_flag& InOperation) noexcept
		: Operation(InOperation), bAcquired(!Operation.test_and_set(std::memory_order_acquire))
	{
	}

	~FInstanceOperation()
	{
		if (bAcquired)
		{
			Operation.clear(std::memory_order_release);
		}
	}

	[[nodiscard]] bool IsAcquired() const noexcept { return bAcquired; }

private:
	std::atomic_flag& Operation;
	bool bAcquired;
};
}

FRuntimeInstance::FRuntimeInstance() noexcept : Identity(AcquireInstanceIdentity()) {}
FRuntimeInstance::~FRuntimeInstance() noexcept = default;

ERuntimeStatus FRuntimeInstance::Measure(const FRuntimeConfig& Config, FRuntimeCapacity& Out,
	std::span<const FStageRegistration> Stages, std::span<const FStageEdge> Edges) noexcept
{
	return FInstanceState::Measure(Config, Out, Stages, Edges);
}

ERuntimeStatus FRuntimeInstance::Prepare(const FRuntimeConfig& Config, std::span<const FStageRegistration> Stages,
	std::span<const FStageEdge> Edges) noexcept
{
	if (HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::OwnerConflict; }
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	if (HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::OwnerConflict; }
	if (Lifecycle == ERuntimeLifecycle::Running)
	{
		return ERuntimeStatus::InvalidTransition;
	}
	if (Identity == 0 || DirectoryEpoch == std::numeric_limits<std::uint64_t>::max())
	{
		return ERuntimeStatus::GenerationExhausted;
	}
	if (State && State->Utility && !State->Utility->Catalog.IsUnique()) { return ERuntimeStatus::Busy; }
	if (State && State->Spatial && State->Spatial->HasExternalReferences()) { return ERuntimeStatus::Busy; }
	if (State && State->Foliage && !State->Foliage.IsUnique()) { return ERuntimeStatus::Busy; }
	if (State && State->BeliefNavigation && !State->BeliefNavigation.IsUnique()) { return ERuntimeStatus::Busy; }
	if (State && State->ConditionBundles && !State->ConditionBundles.IsUnique()) { return ERuntimeStatus::Busy; }
	if (State && State->HfsmPrograms && !State->HfsmPrograms.IsUnique()) { return ERuntimeStatus::Busy; }
	if (State && State->PlanningPrograms && !State->PlanningPrograms.IsUnique()) { return ERuntimeStatus::Busy; }
	FRuntimeCapacity Capacity;
	const ERuntimeStatus Measured = Measure(Config, Capacity, Stages, Edges);
	if (Measured != ERuntimeStatus::Ready)
	{
		return Measured;
	}
	RuntimeSupport::TUnique<FInstanceState> Candidate = RuntimeSupport::TryMakeUnique<FInstanceState>();
	if (!Candidate)
	{
		return ERuntimeStatus::AllocationFailure;
	}
	Candidate->Config = Config;
	Candidate->Capacity = Capacity;
	Candidate->DirectoryEpoch = DirectoryEpoch + 1;
	Candidate->OwnerIdentity = Identity;
	Candidate->StimulusSeeds = State && State->Stimulus ? State->Stimulus->GetSeeds() : State ? State->StimulusSeeds : SavedStimulusSeeds;
	Candidate->HearingSeeds = State && State->Hearing ? State->Hearing->GetSeeds() : State ? State->HearingSeeds : SavedHearingSeeds;
	Candidate->VisionSeeds = State && State->Vision ? State->Vision->GetSeeds() : State ? State->VisionSeeds : SavedVisionSeeds;
	Candidate->CognitionSeeds = State && State->Cognition ? State->Cognition->GetSeeds() : State ? State->CognitionSeeds : SavedCognitionSeeds;
	Candidate->BlackboardSeeds = State && State->Blackboard ? State->Blackboard->GetSeeds() : State ? State->BlackboardSeeds : SavedBlackboardSeeds;
	Candidate->ActionsSeeds = State && State->Actions ? State->Actions->GetSeeds() : State ? State->ActionsSeeds : SavedActionsSeeds;
	Candidate->PlanningSeeds = State && State->Planning ? State->Planning->GetSeeds() : State ? State->PlanningSeeds : SavedPlanningSeeds;
	Candidate->NextAgentOrdinal = State ? State->NextAgentOrdinal : SavedNextAgentOrdinal;
	Candidate->NextSpatialTileIncarnation = State ? State->NextSpatialTileIncarnation : SavedNextSpatialTileIncarnation;
	Candidate->NextSpatialProviderIncarnation = State && State->Spatial ? State->Spatial->Ledger.ReadNextIncarnation()
		: State ? State->NextSpatialProviderIncarnation : SavedNextSpatialProviderIncarnation;
	Candidate->NextSpatialPinOrdinal = State && State->Spatial ? State->Spatial->NextPin
		: State ? State->NextSpatialPinOrdinal : SavedNextSpatialPinOrdinal;
	Candidate->NextSpatialQueryIncarnation = State && State->Spatial && State->Spatial->Queries ? State->Spatial->Queries->NextIncarnation
		: State ? State->NextSpatialQueryIncarnation : SavedNextSpatialQueryIncarnation;
	const ERuntimeStatus ClockReady = Candidate->Clock.Prepare(Config.RateNumerator, Config.RateDenominator, Config.MaxCatchUpSteps);
	if (ClockReady != ERuntimeStatus::Ready)
	{
		return ClockReady;
	}
	if (Config.MaxAgents != 0 && !Candidate->Agents.TryResize(static_cast<std::size_t>(Config.MaxAgents)))
	{
		return ERuntimeStatus::AllocationFailure;
	}
	const ERuntimeStatus StagesReady = Candidate->PrepareStages(Stages, Edges);
	if (StagesReady != ERuntimeStatus::Ready)
	{
		return StagesReady;
	}
	const ERuntimeStatus AdmissionReady = Candidate->Admission.Prepare(Config.Admission);
	if (AdmissionReady != ERuntimeStatus::Ready) { return AdmissionReady; }
	const ERuntimeStatus Claimed = Candidate->ClaimStages(Identity, State.get());
	if (Claimed != ERuntimeStatus::Ready)
	{
		return Claimed;
	}
	Candidate->TransferClaims(State.get());
	State.swap(Candidate);
	DirectoryEpoch = State->DirectoryEpoch;
	for (std::size_t Index = 0; Index < State->StageCount; ++Index)
	{
		State->Stages[Index].Stage->ResetForInstance();
	}
	Lifecycle = ERuntimeLifecycle::Prepared;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeInstance::Start(FRuntimeOwner& Out) noexcept
{
	if (HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::OwnerConflict; }
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	if (HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::OwnerConflict; }
	if (!State)
	{
		return ERuntimeStatus::NotPrepared;
	}
	if (Lifecycle == ERuntimeLifecycle::Running)
	{
		return ERuntimeStatus::OwnerConflict;
	}
	if (Identity == 0 || Epoch == std::numeric_limits<std::uint64_t>::max())
	{
		return ERuntimeStatus::GenerationExhausted;
	}
	if (Lifecycle == ERuntimeLifecycle::Stopped && (State->Stimulus || State->Hearing || State->Vision || State->Cognition || State->Foliage || State->BeliefNavigation || State->Blackboard || State->ConditionBundles || State->Actions || State->HfsmPrograms || State->Planning || State->PlanningPrograms))
	{
		return ERuntimeStatus::InvalidTransition;
	}
	if (State->Utility && State->Utility->Catalog->IsClosed()) { return ERuntimeStatus::InvalidTransition; }
	if (State->Spatial && State->Spatial->bStopped) { return ERuntimeStatus::InvalidTransition; }
	if (State->bOwnedRegistryStopped) { return ERuntimeStatus::InvalidTransition; }
	++Epoch;
	State->ArmStop();
	Lifecycle = ERuntimeLifecycle::Running;
	Out = FRuntimeOwner(Identity, Epoch);
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeInstance::ValidateOwner(FRuntimeOwner Owner) const noexcept
{
	if (!Owner.bHost && HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::StaleOwner; }
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	return HasOwner(Owner) ? ERuntimeStatus::Ready : ERuntimeStatus::StaleOwner;
}

bool FRuntimeInstance::HasOwner(FRuntimeOwner Owner) const noexcept
{
	return Lifecycle == ERuntimeLifecycle::Running && HasHistoryOwner(Owner);
}

bool FRuntimeInstance::HasHistoryOwner(FRuntimeOwner Owner) const noexcept
{
	const std::uint64_t Claim = HostClaimEpoch.load(std::memory_order_acquire);
	return State && Owner.Instance == Identity && Owner.Epoch == Epoch
		&& (Lifecycle == ERuntimeLifecycle::Running || Lifecycle == ERuntimeLifecycle::Stopped)
		&& (Owner.bHost ? Claim == Owner.Epoch : Claim == 0);
}

ERuntimeStatus FRuntimeInstance::ClaimHost(FRuntimeOwner Previous, FRuntimeOwner& Out, FRuntimeConfig& OutConfig, bool bResume) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::OwnerConflict; }
	const bool bStoppedReplayZero = HasHistoryOwner(Previous) && Lifecycle == ERuntimeLifecycle::Stopped
		&& State->Clock.Observe().Tick == 0 && State->Admission.ReplayStopsAt(0);
	if (!HasOwner(Previous) && !bStoppedReplayZero) { return ERuntimeStatus::StaleOwner; }
	if (!bStoppedReplayZero && !State->Clock.Observe().bPaused) { return ERuntimeStatus::InvalidTransition; }
	if (Epoch == std::numeric_limits<std::uint64_t>::max()) { return ERuntimeStatus::GenerationExhausted; }
	FRuntimeClock Candidate = State->Clock;
	if (bResume && !bStoppedReplayZero)
	{
		const auto Resumed = Candidate.Resume();
		if (Resumed != ERuntimeStatus::Ready) { return Resumed; }
	}
	State->Clock = Candidate;
	++Epoch;
	HostClaimEpoch.store(Epoch, std::memory_order_release);
	OutConfig = State->Config;
	Out = FRuntimeOwner(Identity, Epoch, true);
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeInstance::ReleaseHost(FRuntimeOwner Owner) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!Owner.bHost || !HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (Lifecycle != ERuntimeLifecycle::Stopped) { return ERuntimeStatus::InvalidTransition; }
	std::uint64_t Expected = Owner.Epoch;
	return HostClaimEpoch.compare_exchange_strong(Expected, 0, std::memory_order_release)
		? ERuntimeStatus::Ready : ERuntimeStatus::StaleOwner;
}

ERuntimeStatus FRuntimeInstance::StopOwned(FRuntimeOwner Owner) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!Owner.bHost || !HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (Lifecycle != ERuntimeLifecycle::Stopped)
	{
		static_cast<void>(State->StopInstance(State->Clock.Observe().Tick));
		Lifecycle = ERuntimeLifecycle::Stopped;
	}
	return State->StopStatus;
}

ERuntimeStatus FRuntimeInstance::Advance(FRuntimeOwner Owner, double DeltaSeconds, FRuntimeAdvanceResult& Out) noexcept
{
	if (!Owner.bHost && HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::StaleOwner; }
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	if (!HasOwner(Owner))
	{
		return ERuntimeStatus::StaleOwner;
	}
	RuntimeSupport::FScopedFloatingPointEnvironment FloatingPoint;
	if (FloatingPoint.GetStatus() != RuntimeSupport::EFloatingPointEnvironmentStatus::Ready) { return ERuntimeStatus::FloatingPointEnvironmentFailure; }
	FRuntimeAdvanceResult Result;
	FRuntimeClock Candidate = State->Clock;
	ERuntimeStatus Status = ERuntimeStatus::InvalidTransition;
	const std::optional<std::uint64_t> ReplayStop = State->Admission.ReplayStopTick();
	if (Owner.bHost && ReplayStop) { Status = Candidate.AdvanceToBoundary(DeltaSeconds, *ReplayStop, Result); }
	if (Status == ERuntimeStatus::InvalidTransition) { Status = Candidate.Advance(DeltaSeconds, Result); }
	if (Status == ERuntimeStatus::Ready)
	{
		if (!State->Admission.ReplayRangeValid(Result.EndTick))
		{
			const auto Restored = FloatingPoint.Restore();
			NEXUS_ENSURE_MSGF(Restored == RuntimeSupport::EFloatingPointEnvironmentStatus::Ready, "Owner floating point environment restoration failed");
			return Restored == RuntimeSupport::EFloatingPointEnvironmentStatus::Ready ? ERuntimeStatus::InvalidReplay : ERuntimeStatus::FloatingPointEnvironmentFailure;
		}
		State->Clock = Candidate;
		State->RunTicks(Result);
		if (State->Admission.ReplayStopsAt(Result.EndTick))
		{
			Lifecycle = ERuntimeLifecycle::Stopped;
		}
		Result.Stop = State->StopDiagnostics;
		if (State->StopStatus != ERuntimeStatus::Ready && Result.FirstFailure == ERuntimeStatus::Ready) { Result.FirstFailure = State->StopStatus; }
		Out = Result;
	}
	const auto Restored = FloatingPoint.Restore();
	NEXUS_ENSURE_MSGF(Restored == RuntimeSupport::EFloatingPointEnvironmentStatus::Ready, "Owner floating point environment restoration failed");
	return Restored == RuntimeSupport::EFloatingPointEnvironmentStatus::Ready ? Status : ERuntimeStatus::FloatingPointEnvironmentFailure;
}

ERuntimeStatus FRuntimeInstance::StepTicks(FRuntimeOwner Owner, std::uint64_t Count, FRuntimeAdvanceResult& Out) noexcept
{
	if (!Owner.bHost && HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::StaleOwner; }
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	if (!HasOwner(Owner))
	{
		return ERuntimeStatus::StaleOwner;
	}
	RuntimeSupport::FScopedFloatingPointEnvironment FloatingPoint;
	if (FloatingPoint.GetStatus() != RuntimeSupport::EFloatingPointEnvironmentStatus::Ready) { return ERuntimeStatus::FloatingPointEnvironmentFailure; }
	FRuntimeAdvanceResult Result;
	FRuntimeClock Candidate = State->Clock;
	const ERuntimeStatus Status = Candidate.StepTicks(Count, Result);
	if (Status == ERuntimeStatus::Ready)
	{
		if (!State->Admission.ReplayRangeValid(Result.EndTick))
		{
			const auto Restored = FloatingPoint.Restore();
			NEXUS_ENSURE_MSGF(Restored == RuntimeSupport::EFloatingPointEnvironmentStatus::Ready, "Owner floating point environment restoration failed");
			return Restored == RuntimeSupport::EFloatingPointEnvironmentStatus::Ready ? ERuntimeStatus::InvalidReplay : ERuntimeStatus::FloatingPointEnvironmentFailure;
		}
		State->Clock = Candidate;
		State->RunTicks(Result);
		if (State->Admission.ReplayStopsAt(Result.EndTick))
		{
			Lifecycle = ERuntimeLifecycle::Stopped;
		}
		Result.Stop = State->StopDiagnostics;
		if (State->StopStatus != ERuntimeStatus::Ready && Result.FirstFailure == ERuntimeStatus::Ready) { Result.FirstFailure = State->StopStatus; }
		Out = Result;
	}
	const auto Restored = FloatingPoint.Restore();
	NEXUS_ENSURE_MSGF(Restored == RuntimeSupport::EFloatingPointEnvironmentStatus::Ready, "Owner floating point environment restoration failed");
	return Restored == RuntimeSupport::EFloatingPointEnvironmentStatus::Ready ? Status : ERuntimeStatus::FloatingPointEnvironmentFailure;
}

ERuntimeStatus FRuntimeInstance::WakeStage(FRuntimeOwner Owner, std::uint64_t Id) noexcept
{
	if (!Owner.bHost && HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::StaleOwner; }
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	if (!HasOwner(Owner))
	{
		return ERuntimeStatus::StaleOwner;
	}
	const std::size_t Index = State->FindStage(Id);
	if (Index == State->StageCount)
	{
		return ERuntimeStatus::UnknownStage;
	}
	const ERuntimeStatus Recorded = State->Admission.RecordWake(Id, State->Clock.Observe().Tick);
	if (Recorded != ERuntimeStatus::Ready) { return Recorded; }
	State->Stages[Index].Observation.bWakePending = true;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeInstance::SetStageBudget(FRuntimeOwner Owner, std::uint32_t Budget) noexcept
{
	if (!Owner.bHost && HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::StaleOwner; }
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	if (!HasOwner(Owner))
	{
		return ERuntimeStatus::StaleOwner;
	}
	const auto Builtins = EnabledBuiltinStageCount(State->Config);
	if (Budget > UINT32_MAX - Builtins) { return ERuntimeStatus::CapacityExceeded; }
	const ERuntimeStatus Recorded = State->Admission.RecordBudget(Budget, State->Clock.Observe().Tick);
	if (Recorded != ERuntimeStatus::Ready) { return Recorded; }
	State->Config.StageBudget = Budget;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeInstance::ReadStageObservation(FRuntimeOwner Owner, std::uint64_t Id, FStageObservation& Out) const noexcept
{
	if (!Owner.bHost && HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::StaleOwner; }
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	if (!HasHistoryOwner(Owner))
	{
		return ERuntimeStatus::StaleOwner;
	}
	const std::size_t Index = State->FindStage(Id);
	if (Index == State->StageCount)
	{
		return ERuntimeStatus::UnknownStage;
	}
	Out = State->Stages[Index].Observation;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeInstance::CopyStagePublication(FRuntimeOwner Owner, std::uint64_t Id,
	std::span<std::byte> Bytes, FStagePublication& Out) const noexcept
{
	return CopyPublicationOwned(Owner, Id, Bytes, Out, false);
}

ERuntimeStatus FRuntimeInstance::CopyPublicationOwned(FRuntimeOwner Owner, std::uint64_t Id,
	std::span<std::byte> Bytes, FStagePublication& Out, bool bHost) const noexcept
{
	if (!Owner.bHost && HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::StaleOwner; }
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	if (!(bHost ? Owner.bHost && HasHistoryOwner(Owner) : HasOwner(Owner)))
	{
		return ERuntimeStatus::StaleOwner;
	}
	const std::size_t Index = State->FindStage(Id);
	if (Index == State->StageCount)
	{
		return ERuntimeStatus::UnknownStage;
	}
	const FInstanceStageSlot& Slot = State->Stages[Index];
	const FStagePublication Publication = Slot.Observation.Publication;
	if (Bytes.size() < Publication.ByteCount)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	if (Publication.ByteCount != 0)
	{
		const std::span<const std::byte> Source = State->PublicationBuffer(Index, Slot.Active).first(Publication.ByteCount);
		std::copy(Source.begin(), Source.end(), Bytes.begin());
	}
	Out = Publication;
	return ERuntimeStatus::Ready;
}


ERuntimeStatus FRuntimeInstance::RegisterAgent(FRuntimeOwner Owner, FAgentRegistration Registration, FAgentRegistrationResult& Out) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (State->Utility && State->Utility->IsManaged()) { return ERuntimeStatus::InvalidTransition; }
	if ((State->Blackboard || State->Actions || State->Planning) && (State->bPerceptionRecording || State->Admission.Observe().bReplay)) { return ERuntimeStatus::InvalidTransition; }
	std::size_t Index = 0;
	const ERuntimeStatus Found = State->FindAgentSlot(Registration, Index);
	if (Found != ERuntimeStatus::Ready) { return Found; }
	State->CommitAgent(Index, Registration, false, Out);
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::RemoveAgent(FRuntimeOwner Owner, FAgentHandle Handle) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (State->Utility && State->Utility->IsManaged()) { return ERuntimeStatus::InvalidTransition; }
	if ((State->Blackboard || State->Actions || State->Planning) && (State->bPerceptionRecording || State->Admission.Observe().bReplay)) { return ERuntimeStatus::InvalidTransition; }
	return State->RemoveAgent(Handle, State->Clock.Observe().Tick);
}
ERuntimeStatus FRuntimeInstance::ReadAgent(FRuntimeOwner Owner, FAgentHandle Handle, FAgentLogicalKey& Out) const noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	std::size_t Index = 0;
	const ERuntimeStatus Found = State->FindAgent(Handle, Index);
	if (Found == ERuntimeStatus::Ready) { Out = State->Agents[Index].Key; }
	return Found;
}
ERuntimeStatus FRuntimeInstance::ResolveAgent(FRuntimeOwner Owner, FAgentLogicalKey Key, FAgentHandle& Out) const noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	for (std::size_t Index = 0; Index < State->Agents.size(); ++Index)
	{
		const auto& Slot = State->Agents[Index];
		if (Slot.bOccupied && Slot.Key == Key)
		{
			Out = FAgentHandle(Identity, State->DirectoryEpoch, static_cast<std::uint32_t>(Index), Slot.Generation);
			return ERuntimeStatus::Ready;
		}
	}
	return ERuntimeStatus::StaleAgent;
}
FUtilityServiceStatus FRuntimeInstance::RegisterUtilityAgent(FRuntimeOwner Owner, FAgentRegistration Registration,
	FUtilityAgentDefinition Definition, FAgentRegistrationResult& Out) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return {ERuntimeStatus::Busy}; }
	if (!HasOwner(Owner)) { return {ERuntimeStatus::StaleOwner}; }
	if (State->Utility && State->Utility->IsManaged()) { return {ERuntimeStatus::InvalidTransition}; }
	if (!State->Utility) { return {ERuntimeStatus::UtilityDisabled}; }
	std::size_t Index = 0;
	const ERuntimeStatus Found = State->FindAgentSlot(Registration, Index);
	if (Found != ERuntimeStatus::Ready) { return {Found}; }
	FUtilityCatalogTransaction Transaction;
	const auto Published = FUtilityCatalogState::BeginPublish(State->Utility->Catalog, Definition.Profile, Transaction);
	if (Published != EUtilityPublicationStatus::Ready) { return {PublicationStatus(Published)}; }
	const auto Profile = Transaction.CanonicalProfile();
	const auto MappingError = State->Utility->ValidateMappedProfile(Registration.Source, Registration.LogicalId, *Profile);
	if (MappingError) { return {ERuntimeStatus::UtilityFailure, MappingError}; }
	Utility::FUtilityAgentKernel Candidate;
	const auto Error = Candidate.Prepare(Profile, Definition.Bindings);
	if (Error) { return {ERuntimeStatus::UtilityFailure, Error}; }
	const auto Committed = Transaction.Commit();
	if (Committed != EUtilityPublicationStatus::Ready) { return {PublicationStatus(Committed)}; }
	auto& Slot = State->Utility->Slots[Index];
	Slot.Kernel = std::move(Candidate);
	Slot.Preferred = Profile;
	Slot.bFar = Definition.bFar;
	State->CommitAgent(Index, Registration, true, Out);
	return {};
}
FUtilityServiceStatus FRuntimeInstance::SetUtilityPreferredProfile(FRuntimeOwner Owner, FAgentHandle Handle,
	Utility::FUtilityRuntimeProfileLease Profile) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return {ERuntimeStatus::Busy}; }
	if (!HasOwner(Owner)) { return {ERuntimeStatus::StaleOwner}; }
	if (State->Utility && State->Utility->IsManaged()) { return {ERuntimeStatus::InvalidTransition}; }
	std::size_t Index = 0;
	const ERuntimeStatus Found = State->FindUtility(Handle, Index);
	if (Found != ERuntimeStatus::Ready) { return {Found}; }
	auto& Slot = State->Utility->Slots[Index];
	if (Profile)
	{
		FUtilityCatalogTransaction Transaction;
		const auto Published = FUtilityCatalogState::BeginPublish(State->Utility->Catalog, Profile, Transaction);
		if (Published != EUtilityPublicationStatus::Ready) { return {PublicationStatus(Published)}; }
		auto Canonical = Transaction.CanonicalProfile();
		const auto MappingError = State->Utility->ValidateMappedProfile(State->Agents[Index].Key.Source, State->Agents[Index].Key.Id, *Canonical);
		if (MappingError) { return {ERuntimeStatus::UtilityFailure, MappingError}; }
		const auto Committed = Transaction.Commit();
		if (Committed != EUtilityPublicationStatus::Ready) { return {PublicationStatus(Committed)}; }
		Slot.Preferred = std::move(Canonical);
	}
	else
	{
		const auto Effective = Slot.Kernel.SelectInputProfile({});
		const auto MappingError = State->Utility->ValidateMappedProfile(State->Agents[Index].Key.Source, State->Agents[Index].Key.Id, *Effective);
		if (MappingError) { return {ERuntimeStatus::UtilityFailure, MappingError}; }
		Slot.Preferred.reset();
	}
	Slot.Kernel.Wake();
	return {};
}
FUtilityServiceStatus FRuntimeInstance::SetUtilityFacts(FRuntimeOwner Owner, FAgentHandle Handle,
	std::span<const Utility::FUtilityFactSample> Facts, bool bWake) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return {ERuntimeStatus::Busy}; }
	if (!HasOwner(Owner)) { return {ERuntimeStatus::StaleOwner}; }
	if (State->Utility && State->Utility->IsManaged()) { return {ERuntimeStatus::InvalidTransition}; }
	std::size_t Index = 0;
	const ERuntimeStatus Found = State->FindUtility(Handle, Index);
	if (Found != ERuntimeStatus::Ready) { return {Found}; }
	auto& Slot = State->Utility->Slots[Index];
	const auto Profile = Slot.Kernel.SelectInputProfile(Slot.Preferred);
	const auto Error = State->Utility->SetExternalFacts(Index, State->Agents[Index].Key, *Profile, Facts, bWake);
	return Error ? FUtilityServiceStatus{ERuntimeStatus::UtilityFailure, Error} : FUtilityServiceStatus{};
}
FUtilityServiceStatus FRuntimeInstance::SetUtilityTargets(FRuntimeOwner Owner, FAgentHandle Handle, std::uint64_t Sequence,
	std::span<const Utility::FUtilityTargetSample> Targets) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return {ERuntimeStatus::Busy}; }
	if (!HasOwner(Owner)) { return {ERuntimeStatus::StaleOwner}; }
	if (State->Utility && State->Utility->IsManaged()) { return {ERuntimeStatus::InvalidTransition}; }
	std::size_t Index = 0;
	const ERuntimeStatus Found = State->FindUtility(Handle, Index);
	if (Found != ERuntimeStatus::Ready) { return {Found}; }
	auto& Slot = State->Utility->Slots[Index];
	const auto Profile = Slot.Kernel.SelectInputProfile(Slot.Preferred);
	const auto Error = Slot.Kernel.SetTargets(*Profile, Sequence, Targets);
	return Error ? FUtilityServiceStatus{ERuntimeStatus::UtilityFailure, Error} : FUtilityServiceStatus{};
}
FUtilityServiceStatus FRuntimeInstance::WakeUtilityAgent(FRuntimeOwner Owner, FAgentHandle Handle) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return {ERuntimeStatus::Busy}; }
	if (!HasOwner(Owner)) { return {ERuntimeStatus::StaleOwner}; }
	if (State->Utility && State->Utility->IsManaged()) { return {ERuntimeStatus::InvalidTransition}; }
	std::size_t Index = 0;
	const ERuntimeStatus Found = State->FindUtility(Handle, Index);
	if (Found != ERuntimeStatus::Ready) { return {Found}; }
	auto& Slot = State->Utility->Slots[Index];
	Slot.Kernel.Wake();
	return {};
}
FUtilityServiceStatus FRuntimeInstance::CompleteUtilityOption(FRuntimeOwner Owner, FAgentHandle Handle) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return {ERuntimeStatus::Busy}; }
	if (!HasOwner(Owner)) { return {ERuntimeStatus::StaleOwner}; }
	if (State->Utility && State->Utility->IsManaged()) { return {ERuntimeStatus::InvalidTransition}; }
	std::size_t Index = 0;
	const ERuntimeStatus Found = State->FindUtility(Handle, Index);
	if (Found != ERuntimeStatus::Ready) { return {Found}; }
	auto& Slot = State->Utility->Slots[Index];
	Slot.Kernel.Complete(State->Clock.Observe().Tick);
	return {};
}
FUtilityServiceStatus FRuntimeInstance::SetUtilityFar(FRuntimeOwner Owner, FAgentHandle Handle, bool bFar) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return {ERuntimeStatus::Busy}; }
	if (!HasOwner(Owner)) { return {ERuntimeStatus::StaleOwner}; }
	if (State->Utility && State->Utility->IsManaged()) { return {ERuntimeStatus::InvalidTransition}; }
	std::size_t Index = 0;
	const ERuntimeStatus Found = State->FindUtility(Handle, Index);
	if (Found != ERuntimeStatus::Ready) { return {Found}; }
	auto& Slot = State->Utility->Slots[Index];
	Slot.bFar = bFar;
	return {};
}
FUtilityServiceStatus FRuntimeInstance::SetUtilityBudget(FRuntimeOwner Owner, std::uint32_t Budget) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return {ERuntimeStatus::Busy}; }
	if (!HasOwner(Owner)) { return {ERuntimeStatus::StaleOwner}; }
	if (State->Utility && State->Utility->IsManaged()) { return {ERuntimeStatus::InvalidTransition}; }
	if (!State->Utility) { return {ERuntimeStatus::UtilityDisabled}; }
	State->Config.Utility.DecisionBudget = Budget;
	return {};
}
ERuntimeStatus FRuntimeInstance::ReadUtilityObservation(FRuntimeOwner Owner, FAgentHandle Handle,
	FUtilityServiceAgentObservation& Out) const noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	std::size_t Index = 0;
	const ERuntimeStatus Found = State->FindUtility(Handle, Index);
	if (Found != ERuntimeStatus::Ready) { return Found; }
	const auto& Slot = State->Utility->Slots[Index];
	const auto Profile = Slot.Kernel.GetActiveProfile();
	Out = {State->Agents[Index].Key, Slot.Kernel.ReadObservation(), Profile ? Profile->GetCooked().GetRevision() : 0,
		Slot.Preferred ? Slot.Preferred->GetCooked().GetRevision() : 0, Slot.EligibilityCount, Slot.DeferralCount, Slot.LastError, Slot.bFar};
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::CopyUtilityHistory(FRuntimeOwner Owner, FAgentHandle Handle,
	std::span<FUtilityDecisionRecord> OutRecords, std::size_t& OutCount) const noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	std::size_t Index = 0;
	const ERuntimeStatus Found = State->FindUtility(Handle, Index);
	if (Found != ERuntimeStatus::Ready) { return Found; }
	const auto& Slot = State->Utility->Slots[Index];
	if (OutRecords.size() < Slot.HistoryCount) { return ERuntimeStatus::CapacityExceeded; }
	const std::size_t Capacity = State->Config.Utility.HistoryPerAgent;
	for (std::size_t Position = 0; Position < Slot.HistoryCount; ++Position)
	{
		OutRecords[Position] = State->Utility->History[Index * Capacity + (Slot.HistoryStart + Position) % Capacity];
	}
	OutCount = Slot.HistoryCount;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeInstance::AcquireUtilityPublisher(FRuntimeOwner Owner, FUtilityRevisionPublisher& Out) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Utility) { return ERuntimeStatus::UtilityDisabled; }
	if (State->Utility->Mode == FRuntimeUtilityState::EMode::Replay) { return ERuntimeStatus::InvalidReplay; }
	Out = FUtilityCatalogState::MakePublisher(State->Utility->Catalog);
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::BeginUtilityRecording(FRuntimeOwner Owner) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Utility) { return ERuntimeStatus::UtilityDisabled; }
	if (State->Config.Stimulus.bEnabled || State->Config.Hearing.bEnabled || State->Config.Vision.bEnabled || State->Config.Attention.bEnabled || State->Config.Beliefs.bEnabled || State->Config.Blackboard.bEnabled || State->Config.ConditionBundles.bEnabled || State->Config.Actions.bHfsmEnabled || State->Config.Actions.bReservationsEnabled || State->Config.HfsmPrograms.bEnabled || State->Config.Planning.bGoapEnabled || State->Config.Planning.bHtnEnabled || State->Config.PlanningPrograms.bEnabled) { return ERuntimeStatus::InvalidReplay; }
	auto& Utility = *State->Utility;
	if (Utility.IsManaged() || State->Clock.Observe().Tick != 0 || State->Config.Admission.TraceRecordsPerStream == 0) { return ERuntimeStatus::InvalidTransition; }
	for (std::size_t Index = 0; Index < State->Agents.size(); ++Index)
	{
		if (State->Agents[Index].bOccupied) { return ERuntimeStatus::InvalidTransition; }
	}
	Utility.Setup = {State->NextAgentOrdinal, State->Config.Utility, 0, Utility.Captures ? Utility.Captures->NextOrdinal : 1};
	Utility.Mode = FRuntimeUtilityState::EMode::Recording;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::ReadUtilityReplaySetup(FRuntimeOwner Owner, FUtilityReplaySetup& Out) const noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Utility) { return ERuntimeStatus::UtilityDisabled; }
	const auto& Utility = *State->Utility;
	if (State->bRuntimeRecording || State->bRuntimeReplay) { return ERuntimeStatus::InvalidReplay; }
	if (Lifecycle != ERuntimeLifecycle::Stopped || !Utility.Catalog->IsClosed() || Utility.Mode != FRuntimeUtilityState::EMode::Recording) { return ERuntimeStatus::InvalidTransition; }
	Out = Utility.Setup;
	Out.ManifestCount = Utility.Catalog->PublishedCount();
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::CopyUtilityCatalogVisibility(FRuntimeOwner Owner, std::span<FUtilityCatalogVisibility> Out, std::size_t& OutCount) const noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Utility) { return ERuntimeStatus::UtilityDisabled; }
	const auto& Utility = *State->Utility;
	if (Lifecycle != ERuntimeLifecycle::Stopped || (Utility.Mode != FRuntimeUtilityState::EMode::Recording && !State->bRuntimeReplay)) { return ERuntimeStatus::InvalidTransition; }
	if (!RuntimeReplayOutput::Disjoint({std::as_bytes(Out), RuntimeReplayOutput::Bytes(OutCount)})) { return ERuntimeStatus::InvalidConfiguration; }
	if (Out.size() < Utility.VisibilityCount) { return ERuntimeStatus::CapacityExceeded; }
	if (Utility.VisibilityCount != 0) { std::copy_n(Utility.Visibility.data(), Utility.VisibilityCount, Out.data()); }
	OutCount = Utility.VisibilityCount;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::CopyUtilityCatalogRevision(FRuntimeOwner Owner, std::uint32_t Index, std::span<std::byte> Bytes,
	FUtilityRevisionKey& OutKey, std::size_t& OutWritten) const noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Utility) { return ERuntimeStatus::UtilityDisabled; }
	const auto& Utility = *State->Utility;
	if (Lifecycle != ERuntimeLifecycle::Stopped || (Utility.Mode != FRuntimeUtilityState::EMode::Recording && !State->bRuntimeReplay)) { return ERuntimeStatus::InvalidTransition; }
	if (!RuntimeReplayOutput::Disjoint({Bytes, RuntimeReplayOutput::Bytes(OutKey), RuntimeReplayOutput::Bytes(OutWritten)})) { return ERuntimeStatus::InvalidConfiguration; }
	FUtilityCatalogEntryView Entry;
	const auto Read = Utility.Catalog->ReadEntry(Index, Utility.Catalog->PublishedCount(), Entry);
	if (Read != EUtilityPublicationStatus::Ready) { return PublicationStatus(Read); }
	const auto Source = Entry.Profile->GetCooked().GetBytes();
	if (Bytes.size() < Source.size()) { return ERuntimeStatus::CapacityExceeded; }
	std::copy(Source.begin(), Source.end(), Bytes.begin());
	OutKey = Entry.Key;
	OutWritten = Source.size();
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::PrepareUtilityReplay(FRuntimeOwner Owner, const FUtilityReplaySetup& Setup,
	std::span<const FUtilityReplayRevisionView> Manifest, std::span<const FUtilityCatalogVisibility> Visibility,
	std::span<const FAdmissionReplayRecord> Records, std::span<const FAdmissionControlRecord> Controls) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Utility) { return ERuntimeStatus::UtilityDisabled; }
	if (State->Config.Stimulus.bEnabled || State->Config.Hearing.bEnabled || State->Config.Vision.bEnabled || State->Config.Attention.bEnabled || State->Config.Beliefs.bEnabled || State->Config.Blackboard.bEnabled || State->Config.ConditionBundles.bEnabled || State->Config.Actions.bHfsmEnabled || State->Config.Actions.bReservationsEnabled || State->Config.HfsmPrograms.bEnabled || State->Config.Planning.bGoapEnabled || State->Config.Planning.bHtnEnabled || State->Config.PlanningPrograms.bEnabled) { return ERuntimeStatus::InvalidReplay; }
	auto& Utility = *State->Utility;
	if (State->Clock.Observe().Tick != 0 || Utility.IsManaged() || State->Admission.Observe().bReplay
		|| !Utility.Catalog.IsUnique()) { return ERuntimeStatus::InvalidTransition; }
	for (std::size_t Index = 0; Index < State->Admission.Streams.size(); ++Index)
	{
		if (State->Admission.Streams[Index].bAttached) { return ERuntimeStatus::InvalidTransition; }
	}
	for (std::size_t Index = 0; Index < State->Agents.size(); ++Index)
	{
		if (State->Agents[Index].bOccupied) { return ERuntimeStatus::InvalidTransition; }
	}
	if (!(Setup.InitialUtility == State->Config.Utility) || Setup.NextAgentOrdinal < State->NextAgentOrdinal
		|| Setup.NextAgentOrdinal == UINT64_MAX || Setup.NextCaptureOrdinal == UINT64_MAX
		|| Setup.NextCaptureOrdinal < (Utility.Captures ? Utility.Captures->NextOrdinal : 1) || Setup.ManifestCount != Manifest.size()
		|| Manifest.size() > State->Config.Utility.Catalog.MaxRevisions || Visibility.size() > Utility.Visibility.size())
	{
		return ERuntimeStatus::InvalidReplay;
	}
	std::uint64_t PreviousTick = 0;
	std::uint32_t PreviousPrefix = 0;
	for (const auto& Entry : Visibility)
	{
		if (Entry.Tick <= PreviousTick || Entry.PublishedPrefix <= PreviousPrefix || Entry.PublishedPrefix > Manifest.size()) { return ERuntimeStatus::InvalidReplay; }
		PreviousTick = Entry.Tick; PreviousPrefix = Entry.PublishedPrefix;
	}
	for (const auto& Control : Controls)
	{
		if (Control.Kind == EAdmissionControlKind::StageBudget && Control.Budget == UINT32_MAX) { return ERuntimeStatus::InvalidReplay; }
		if (Control.Kind == EAdmissionControlKind::Stop && PreviousTick > Control.Tick) { return ERuntimeStatus::InvalidReplay; }
	}
	RuntimeSupport::TShared<FUtilityCatalogState> Candidate;
	const auto Prepared = FUtilityCatalogState::Prepare(State->Config.Utility.Catalog, Candidate);
	if (Prepared != EUtilityPublicationStatus::Ready) { return PublicationStatus(Prepared); }
	for (const auto& Revision : Manifest)
	{
		Utility::FUtilityRuntimeProfileLease Profile;
		const auto Loaded = Utility::FUtilityRuntimeProfile::LoadScalar(Revision.CanonicalBytes, Profile);
		if (Loaded) { return Loaded.Status == Utility::EUtilityProfileStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidReplay; }
		FUtilityCatalogTransaction Transaction;
		const auto Published = FUtilityCatalogState::BeginPublish(Candidate, Profile, Transaction);
		if (Published != EUtilityPublicationStatus::Ready) { return PublicationStatus(Published); }
		if (!(Transaction.Key() == Revision.Key)) { return ERuntimeStatus::InvalidReplay; }
		const auto OldCount = Candidate->PublishedCount();
		const auto Committed = Transaction.Commit();
		if (Committed != EUtilityPublicationStatus::Ready) { return PublicationStatus(Committed); }
		if (Candidate->PublishedCount() != OldCount + 1) { return ERuntimeStatus::InvalidReplay; }
	}
	const auto Replay = State->Admission.PrepareReplay(Records, Controls);
	if (Replay != ERuntimeStatus::Ready) { return Replay; }
	Utility.Catalog = std::move(Candidate);
	if (!Visibility.empty()) { std::copy(Visibility.begin(), Visibility.end(), Utility.Visibility.begin()); }
	Utility.VisibilityCount = static_cast<std::uint32_t>(Visibility.size());
	Utility.Setup = Setup;
	Utility.VisiblePrefix = 0;
	Utility.ReplayVisibility = 0;
	Utility.Mode = FRuntimeUtilityState::EMode::Replay;
	State->NextAgentOrdinal = Setup.NextAgentOrdinal;
	if (Utility.Captures) { Utility.Captures->NextOrdinal = Setup.NextCaptureOrdinal; }
	State->Admission.StartReplay(*State);
	if (State->Admission.ReplayStopsAt(0)) { Lifecycle = ERuntimeLifecycle::Stopped; }
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeInstance::AdoptEndpointRegistry(FRuntimeOwner Owner,
	RuntimeSupport::TUnique<AITransport::FEndpointRegistry>&& Registry) noexcept
{
	if (HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::StaleOwner; }
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (Owner.bHost || !HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Clock.Observe().bPaused || State->OwnedRegistry) { return ERuntimeStatus::InvalidTransition; }
	if (!Registry) { return ERuntimeStatus::InvalidConfiguration; }
	AITransport::FEndpointRegistryDescription Description;
	if (Registry->Describe(Description) != AITransport::ETransportStatus::Success || Description.bShutdown) { return ERuntimeStatus::InvalidConfiguration; }
	std::array<AITransport::FRequestBinding, MaxAdmissionStreamCount> Bindings;
	std::size_t Count = 0;
	for (std::size_t Index = 0; Index < State->Admission.Streams.size(); ++Index)
	{
		const FAdmissionStream& Stream = State->Admission.Streams[Index];
		if (Stream.bAttached && !Stream.bClosed) { Bindings[Count++] = Stream.Binding; }
	}
	if (Registry->ValidateOwnedRequestBindings(std::span{Bindings}.first(Count)) != AITransport::ETransportStatus::Success)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	const std::uint64_t Budget = (std::min)(State->Config.MaxReservedBytes, static_cast<std::uint64_t>(std::numeric_limits<std::ptrdiff_t>::max()));
	const std::uint64_t Available = Budget - State->Capacity.ReservedBytes;
	if (sizeof(AITransport::FEndpointRegistry) > Available
		|| Description.Capacity.ReservedBytes > Available - sizeof(AITransport::FEndpointRegistry)) { return ERuntimeStatus::CapacityExceeded; }
	const std::uint64_t Bytes = sizeof(AITransport::FEndpointRegistry) + Description.Capacity.ReservedBytes;
	State->OwnedRegistry = std::move(Registry);
	State->Capacity.OwnedRegistryBytes = Bytes;
	State->Capacity.ReservedBytes += Bytes;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeInstance::AttachRequestServer(FRuntimeOwner Owner, AITransport::FRequestReader&& Reader,
	AITransport::FReplyWriter&& Writer) noexcept
{
	if (!Owner.bHost && HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::StaleOwner; }
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	return State->Admission.Attach(std::move(Reader), std::move(Writer));
}

ERuntimeStatus FRuntimeInstance::DetachRequestServer(FRuntimeOwner Owner, std::uint64_t Source) noexcept
{
	if (!Owner.bHost && HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::StaleOwner; }
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (State->Admission.Observe().bReplay) { return ERuntimeStatus::InvalidReplay; }
	return State->Admission.Detach(*State, Source, State->Clock.Observe().Tick);
}

ERuntimeStatus FRuntimeInstance::TryExtractAdmissionTrace(FRuntimeOwner Owner, std::uint64_t Source,
	FAdmissionTraceBuffers Buffers, FAdmissionTraceRecord& Out) noexcept
{
	if (!Owner.bHost && HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::StaleOwner; }
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	return State->Admission.Extract(Source, Buffers, Out);
}

ERuntimeStatus FRuntimeInstance::TryExtractAdmissionControl(FRuntimeOwner Owner, FAdmissionControlRecord& Out) noexcept
{
	if (!Owner.bHost && HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::StaleOwner; }
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	return State->Admission.ExtractControl(Out);
}

ERuntimeStatus FRuntimeInstance::PrepareAdmissionReplay(FRuntimeOwner Owner, std::span<const FAdmissionReplayRecord> Records,
	std::span<const FAdmissionControlRecord> Controls) noexcept
{
	if (!Owner.bHost && HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::StaleOwner; }
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (State->Clock.Observe().Tick != 0) { return ERuntimeStatus::InvalidTransition; }
	if (State->Config.Utility.bEnabled || State->Config.Stimulus.bEnabled || State->Config.Hearing.bEnabled || State->Config.Vision.bEnabled || State->Config.Attention.bEnabled || State->Config.Beliefs.bEnabled || State->Config.Blackboard.bEnabled || State->Config.ConditionBundles.bEnabled || State->Config.Actions.bHfsmEnabled || State->Config.Actions.bReservationsEnabled || State->Config.HfsmPrograms.bEnabled || State->Config.Planning.bGoapEnabled || State->Config.Planning.bHtnEnabled || State->Config.PlanningPrograms.bEnabled) { return ERuntimeStatus::InvalidReplay; }
	const ERuntimeStatus Status = State->Admission.PrepareReplay(Records, Controls);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	State->Admission.StartReplay(*State);
	if (State->Admission.ReplayStopsAt(0)) { Lifecycle = ERuntimeLifecycle::Stopped; }
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeInstance::Pause(FRuntimeOwner Owner) noexcept
{
	if (!Owner.bHost && HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::StaleOwner; }
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	return HasOwner(Owner) ? State->Clock.Pause() : ERuntimeStatus::StaleOwner;
}

ERuntimeStatus FRuntimeInstance::Resume(FRuntimeOwner Owner) noexcept
{
	if (!Owner.bHost && HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::StaleOwner; }
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	return HasOwner(Owner) ? State->Clock.Resume() : ERuntimeStatus::StaleOwner;
}

ERuntimeStatus FRuntimeInstance::Stop() noexcept
{
	if (HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::OwnerConflict; }
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	if (HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::OwnerConflict; }
	if (State)
	{
		static_cast<void>(State->StopInstance(State->Clock.Observe().Tick));
		Lifecycle = ERuntimeLifecycle::Stopped;
	}
	return State ? State->StopStatus : ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeInstance::Reset() noexcept
{
	if (HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::OwnerConflict; }
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	if (HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::OwnerConflict; }
	if (Lifecycle == ERuntimeLifecycle::Running)
	{
		return ERuntimeStatus::InvalidTransition;
	}
	if (State && State->Utility && !State->Utility->Catalog.IsUnique()) { return ERuntimeStatus::Busy; }
	if (State && State->Spatial && State->Spatial->HasExternalReferences()) { return ERuntimeStatus::Busy; }
	if (State && State->Foliage && !State->Foliage.IsUnique()) { return ERuntimeStatus::Busy; }
	if (State && State->BeliefNavigation && !State->BeliefNavigation.IsUnique()) { return ERuntimeStatus::Busy; }
	if (State && State->ConditionBundles && !State->ConditionBundles.IsUnique()) { return ERuntimeStatus::Busy; }
	if (State && State->HfsmPrograms && !State->HfsmPrograms.IsUnique()) { return ERuntimeStatus::Busy; }
	if (State && State->PlanningPrograms && !State->PlanningPrograms.IsUnique()) { return ERuntimeStatus::Busy; }
	if (State)
	{
		SavedNextAgentOrdinal = State->NextAgentOrdinal;
		SavedStimulusSeeds = State->Stimulus ? State->Stimulus->GetSeeds() : State->StimulusSeeds;
		SavedHearingSeeds = State->Hearing ? State->Hearing->GetSeeds() : State->HearingSeeds;
		SavedVisionSeeds = State->Vision ? State->Vision->GetSeeds() : State->VisionSeeds;
		SavedCognitionSeeds = State->Cognition ? State->Cognition->GetSeeds() : State->CognitionSeeds;
		SavedBlackboardSeeds = State->Blackboard ? State->Blackboard->GetSeeds() : State->BlackboardSeeds;
		SavedActionsSeeds = State->Actions ? State->Actions->GetSeeds() : State->ActionsSeeds;
		SavedPlanningSeeds = State->Planning ? State->Planning->GetSeeds() : State->PlanningSeeds;
		SavedNextSpatialTileIncarnation = State->NextSpatialTileIncarnation;
		SavedNextSpatialProviderIncarnation = State->Spatial ? State->Spatial->Ledger.ReadNextIncarnation() : State->NextSpatialProviderIncarnation;
		SavedNextSpatialPinOrdinal = State->Spatial ? State->Spatial->NextPin : State->NextSpatialPinOrdinal;
		SavedNextSpatialQueryIncarnation = State->Spatial && State->Spatial->Queries ? State->Spatial->Queries->NextIncarnation : State->NextSpatialQueryIncarnation;
	}
	State.reset();
	Lifecycle = ERuntimeLifecycle::Unprepared;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeInstance::TryObserve(FRuntimeObservation& Out) const noexcept
{
	return ObserveOwned({}, Out);
}

ERuntimeStatus FRuntimeInstance::ObserveOwned(FRuntimeOwner Owner, FRuntimeObservation& Out) const noexcept
{
	if (!Owner.bHost && HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::OwnerConflict; }
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	if (Owner.bHost ? !HasHistoryOwner(Owner) : HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::OwnerConflict; }
	FRuntimeObservation Candidate;
	Candidate.Lifecycle = Lifecycle;
	Candidate.Generation = Epoch;
	if (State)
	{
		Candidate.Config = State->Config;
		Candidate.Capacity = State->Capacity;
		Candidate.Clock = State->Clock.Observe();
		if (State->Utility) { Candidate.Utility = State->Utility->Frame; }
		if (State->Spatial) { Candidate.Spatial = State->Spatial->Frame; }
		Candidate.Admission = State->Admission.Observe();
		Candidate.Stop = State->StopDiagnostics;
	}
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
}
