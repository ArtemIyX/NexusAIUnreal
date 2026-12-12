#include "AIRuntime/RuntimeInstance.h"
#include "RuntimeInstanceState.h"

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
	Candidate->NextAgentOrdinal = State ? State->NextAgentOrdinal : SavedNextAgentOrdinal;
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

ERuntimeStatus FRuntimeInstance::ClaimHost(FRuntimeOwner Previous, FRuntimeOwner& Out, FRuntimeConfig& OutConfig) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (HostClaimEpoch.load(std::memory_order_acquire) != 0) { return ERuntimeStatus::OwnerConflict; }
	const bool bStoppedReplayZero = HasHistoryOwner(Previous) && Lifecycle == ERuntimeLifecycle::Stopped
		&& State->Clock.Observe().Tick == 0 && State->Admission.ReplayStopsAt(0);
	if (!HasOwner(Previous) && !bStoppedReplayZero) { return ERuntimeStatus::StaleOwner; }
	if (!bStoppedReplayZero && !State->Clock.Observe().bPaused) { return ERuntimeStatus::InvalidTransition; }
	if (Epoch == std::numeric_limits<std::uint64_t>::max()) { return ERuntimeStatus::GenerationExhausted; }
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
	FRuntimeAdvanceResult Result;
	FRuntimeClock Candidate = State->Clock;
	ERuntimeStatus Status = ERuntimeStatus::InvalidTransition;
	const std::optional<std::uint64_t> ReplayStop = State->Admission.ReplayStopTick();
	if (Owner.bHost && ReplayStop) { Status = Candidate.AdvanceToBoundary(DeltaSeconds, *ReplayStop, Result); }
	if (Status == ERuntimeStatus::InvalidTransition) { Status = Candidate.Advance(DeltaSeconds, Result); }
	if (Status == ERuntimeStatus::Ready)
	{
		if (!State->Admission.ReplayRangeValid(Result.EndTick)) { return ERuntimeStatus::InvalidReplay; }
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
	return Status;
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
	FRuntimeAdvanceResult Result;
	FRuntimeClock Candidate = State->Clock;
	const ERuntimeStatus Status = Candidate.StepTicks(Count, Result);
	if (Status == ERuntimeStatus::Ready)
	{
		if (!State->Admission.ReplayRangeValid(Result.EndTick)) { return ERuntimeStatus::InvalidReplay; }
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
	return Status;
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
	if (State->Config.Utility.bEnabled && Budget == std::numeric_limits<std::uint32_t>::max()) { return ERuntimeStatus::CapacityExceeded; }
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
	return State->RemoveAgent(Handle);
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
	if (!State->Utility) { return {ERuntimeStatus::UtilityDisabled}; }
	std::size_t Index = 0;
	const ERuntimeStatus Found = State->FindAgentSlot(Registration, Index);
	if (Found != ERuntimeStatus::Ready) { return {Found}; }
	Utility::FUtilityAgentKernel Candidate;
	const auto Error = Candidate.Prepare(Definition.Profile, Definition.Bindings);
	if (Error) { return {ERuntimeStatus::UtilityFailure, Error}; }
	auto& Slot = State->Utility->Slots[Index];
	Slot.Kernel = std::move(Candidate);
	Slot.Preferred = Definition.Profile;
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
	std::size_t Index = 0;
	const ERuntimeStatus Found = State->FindUtility(Handle, Index);
	if (Found != ERuntimeStatus::Ready) { return {Found}; }
	auto& Slot = State->Utility->Slots[Index];
	Slot.Preferred = std::move(Profile);
	Slot.Kernel.Wake();
	return {};
}
FUtilityServiceStatus FRuntimeInstance::SetUtilityFacts(FRuntimeOwner Owner, FAgentHandle Handle,
	std::span<const Utility::FUtilityFactSample> Facts, bool bWake) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return {ERuntimeStatus::Busy}; }
	if (!HasOwner(Owner)) { return {ERuntimeStatus::StaleOwner}; }
	std::size_t Index = 0;
	const ERuntimeStatus Found = State->FindUtility(Handle, Index);
	if (Found != ERuntimeStatus::Ready) { return {Found}; }
	auto& Slot = State->Utility->Slots[Index];
	const auto Profile = Slot.Kernel.SelectInputProfile(Slot.Preferred);
	const auto Error = Slot.Kernel.SetFacts(*Profile, Facts, bWake);
	return Error ? FUtilityServiceStatus{ERuntimeStatus::UtilityFailure, Error} : FUtilityServiceStatus{};
}
FUtilityServiceStatus FRuntimeInstance::SetUtilityTargets(FRuntimeOwner Owner, FAgentHandle Handle, std::uint64_t Sequence,
	std::span<const Utility::FUtilityTargetSample> Targets) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return {ERuntimeStatus::Busy}; }
	if (!HasOwner(Owner)) { return {ERuntimeStatus::StaleOwner}; }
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
	return State->Admission.Detach(Source, State->Clock.Observe().Tick);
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
	if (State->Config.Utility.bEnabled)
	{
		for (const FAdmissionControlRecord& Control : Controls)
		{
			if (Control.Kind == EAdmissionControlKind::StageBudget && Control.Budget == std::numeric_limits<std::uint32_t>::max())
			{
				return ERuntimeStatus::InvalidReplay;
			}
		}
	}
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
	if (State) { SavedNextAgentOrdinal = State->NextAgentOrdinal; }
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
		Candidate.Admission = State->Admission.Observe();
		Candidate.Stop = State->StopDiagnostics;
	}
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
}
