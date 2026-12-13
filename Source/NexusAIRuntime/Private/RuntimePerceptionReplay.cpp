#include "AIRuntime/RuntimePerceptionReplay.h"
#include "AIRuntime/RuntimeInstance.h"
#include "RuntimeInstanceState.h"

namespace Nexus::AIRuntime
{
namespace
{
class FPerceptionOperation
{
public:
	explicit FPerceptionOperation(std::atomic_flag& InFlag) noexcept
		: Flag(InFlag), bAcquired(!Flag.test_and_set(std::memory_order_acquire)) {}
	~FPerceptionOperation() { if (bAcquired) { Flag.clear(std::memory_order_release); } }
	explicit operator bool() const noexcept { return bAcquired; }
private:
	std::atomic_flag& Flag;
	bool bAcquired;
};
bool PerceptionSeedsValid(FRuntimeStimulusSeeds Stimulus, FRuntimeHearingSeeds Hearing) noexcept
{
	return Stimulus.NextFramePin != 0 && Stimulus.NextFramePin != UINT64_MAX
		&& Stimulus.NextAmbientControl != 0 && Stimulus.NextAmbientControl != UINT64_MAX
		&& Hearing.NextListener != 0 && Hearing.NextListener != UINT64_MAX
		&& Hearing.NextResult != 0 && Hearing.NextResult != UINT64_MAX;
}
bool PerceptionPristine(const FInstanceState& State) noexcept
{
	return State.Clock.Observe().Tick == 0 && (!State.Stimulus || State.Stimulus->IsPristine())
		&& (!State.Hearing || State.Hearing->IsPristine());
}
}
ERuntimeStatus FRuntimeInstance::BeginPerceptionRecording(FRuntimeOwner Owner) noexcept
{
	FPerceptionOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Stimulus || State->Config.Utility.bEnabled || State->Config.Spatial.bEnabled) { return ERuntimeStatus::InvalidReplay; }
	if (State->bPerceptionRecording || State->Admission.Observe().bReplay || !PerceptionPristine(*State)
		|| State->Config.Admission.TraceRecordsPerStream == 0) { return ERuntimeStatus::InvalidTransition; }
	const auto Stimulus = State->Stimulus->GetSeeds();
	const auto Hearing = State->Hearing ? State->Hearing->GetSeeds() : State->HearingSeeds;
	if (!PerceptionSeedsValid(Stimulus, Hearing)) { return ERuntimeStatus::GenerationExhausted; }
	State->StimulusSeeds = Stimulus; State->HearingSeeds = Hearing;
	State->PerceptionInitialBudget = State->Config.StageBudget;
	State->bPerceptionRecording = true;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::ReadPerceptionReplaySetup(FRuntimeOwner Owner, FPerceptionReplaySetup& Out) const noexcept
{
	FPerceptionOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->bPerceptionRecording || Lifecycle != ERuntimeLifecycle::Stopped) { return ERuntimeStatus::InvalidTransition; }
	FPerceptionReplaySetup Candidate{State->Config, State->StimulusSeeds, State->HearingSeeds};
	Candidate.Config.StageBudget = State->PerceptionInitialBudget;
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::PreparePerceptionReplay(FRuntimeOwner Owner, const FPerceptionReplaySetup& Setup,
	std::span<const FAdmissionReplayRecord> Records, std::span<const FAdmissionControlRecord> Controls) noexcept
{
	FPerceptionOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Stimulus || State->Config.Utility.bEnabled || State->Config.Spatial.bEnabled
		|| !(Setup.Config == State->Config) || !PerceptionSeedsValid(Setup.Stimulus, Setup.Hearing)) { return ERuntimeStatus::InvalidReplay; }
	if (State->bPerceptionRecording || State->Admission.Observe().bReplay || !PerceptionPristine(*State)) { return ERuntimeStatus::InvalidTransition; }
	for (const auto& Stream : State->Admission.Streams) { if (Stream.bAttached) { return ERuntimeStatus::InvalidTransition; } }
	const auto StimulusSeed = State->Stimulus->GetSeeds();
	const auto HearingSeed = State->Hearing ? State->Hearing->GetSeeds() : State->HearingSeeds;
	if (Setup.Stimulus.NextFramePin < StimulusSeed.NextFramePin || Setup.Stimulus.NextAmbientControl < StimulusSeed.NextAmbientControl
		|| Setup.Hearing.NextListener < HearingSeed.NextListener || Setup.Hearing.NextResult < HearingSeed.NextResult) { return ERuntimeStatus::InvalidReplay; }
	const auto Builtins = EnabledBuiltinStageCount(State->Config);
	for (const auto& Control : Controls)
	{
		if (Control.Kind == EAdmissionControlKind::StageBudget && Control.Budget > UINT32_MAX - Builtins) { return ERuntimeStatus::InvalidReplay; }
	}
	auto Stimulus = RuntimeSupport::TryMakeUnique<FRuntimeStimulusState>();
	if (!Stimulus) { return ERuntimeStatus::AllocationFailure; }
	auto Status = Stimulus->Prepare(State->Config.Stimulus, State->OwnerIdentity, State->DirectoryEpoch,
		State->Config.RateNumerator, State->Config.RateDenominator);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	Status = Stimulus->SetSeeds(Setup.Stimulus);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	RuntimeSupport::TUnique<FRuntimeHearingState> Hearing;
	if (State->Hearing)
	{
		Hearing = RuntimeSupport::TryMakeUnique<FRuntimeHearingState>();
		if (!Hearing) { return ERuntimeStatus::AllocationFailure; }
		Status = Hearing->Prepare(State->Config.Hearing, State->OwnerIdentity, State->DirectoryEpoch,
			State->Config.RateNumerator, State->Config.RateDenominator);
		if (Status != ERuntimeStatus::Ready) { return Status; }
		Status = Hearing->SetSeeds(Setup.Hearing);
		if (Status != ERuntimeStatus::Ready) { return Status; }
	}
	Status = State->Admission.PrepareReplay(Records, Controls);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	State->Stimulus = std::move(Stimulus); State->Hearing = std::move(Hearing);
	State->StimulusSeeds = Setup.Stimulus; State->HearingSeeds = Setup.Hearing;
	State->PerceptionInitialBudget = Setup.Config.StageBudget;
	State->Admission.StartReplay(*State);
	if (State->Admission.ReplayStopsAt(0)) { Lifecycle = ERuntimeLifecycle::Stopped; }
	return ERuntimeStatus::Ready;
}
}
