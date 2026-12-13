#include "AIRuntime/RuntimePerceptionReplay.h"
#include "AIRuntime/RuntimeInstance.h"
#include "RuntimeInstanceState.h"
#include "AITransport/OwnedMessageLane.h"

#include <algorithm>
#include <limits>
#include <tuple>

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
bool PerceptionSeedsValid(FRuntimeStimulusSeeds Stimulus, FRuntimeHearingSeeds Hearing, FRuntimeVisionSeeds Vision, FRuntimeCognitionSeeds Cognition, FRuntimeBlackboardSeeds Blackboard, FRuntimeActionsSeeds Actions, FRuntimePlanningSeeds Planning, std::uint64_t NextAgentOrdinal) noexcept
{
	return Stimulus.NextFramePin != 0
		&& Stimulus.NextAmbientControl != 0
		&& Hearing.NextListener != 0 && Hearing.NextResult != 0
		&& Vision.Kernel.NextSequence != 0
		&& Vision.Kernel.NextObservation != 0
		&& Vision.NextProviderIncarnation != 0
		&& Vision.NextDomainIncarnation != 0
		&& Cognition.NextAudience != 0
		&& Cognition.NextCue != 0
		&& Cognition.NextVisionEvidence != 0
		&& Blackboard.NextBoard != 0 && Actions.NextMachine != 0 && Actions.NextLease != 0
		&& Actions.NextInvocation != 0 && Actions.NextEvent != 0 && Planning.NextGoal != 0 && Planning.NextPlan != 0 && NextAgentOrdinal != 0;
}
bool PerceptionPristine(const FInstanceState& State) noexcept
{
	for (const auto& Agent : State.Agents) { if (Agent.bOccupied) { return false; } }
	return State.Clock.Observe().Tick == 0 && (!State.Stimulus || State.Stimulus->IsPristine())
		&& (!State.Hearing || State.Hearing->IsPristine()) && (!State.Vision || State.Vision->IsPristine())
		&& (!State.Cognition || State.Cognition->IsPristine()) && (!State.Blackboard || State.Blackboard->IsPristine())
		&& (!State.Actions || State.Actions->IsPristine()) && (!State.Planning || State.Planning->IsPristine());
}
bool PerceptionDescriptorEqual(const FProviderDescriptor& A, const FProviderDescriptor& B) noexcept
{
	return std::tie(A.Id,A.Mode,A.Capabilities,A.Units,A.Peer,A.RequestSchema,A.ResultSchema,A.MaxInFlight)
		== std::tie(B.Id,B.Mode,B.Capabilities,B.Units,B.Peer,B.RequestSchema,B.ResultSchema,B.MaxInFlight);
}
bool PerceptionProviderValid(const FVisionProviderSetup& Setup, const FRuntimeVisionConfig& Config) noexcept
{
	const auto& D = Setup.Descriptor;
	const bool Solid = D.Capabilities == static_cast<std::uint64_t>(EVisionProviderCapability::SolidRays)
		&& D.RequestSchema == VisionSolidRequestSchema && D.ResultSchema == VisionSolidResultSchema;
	const bool Media = D.Capabilities == static_cast<std::uint64_t>(EVisionProviderCapability::MediaTransmittance)
		&& D.RequestSchema == VisionMediaRequestSchema && D.ResultSchema == VisionMediaResultSchema
		&& Config.MediaSupport != EVisionMediaSupport::Disabled;
	return D.Id != 0 && D.Mode == EProviderMode::ExternalAsync && D.Units == EProviderUnits::Metres
		&& D.Peer.Source != 0 && D.Peer.Generation != 0 && D.Peer.Connection != 0 && (Solid || Media)
		&& D.MaxInFlight != 0 && D.MaxInFlight <= Config.LogicalCreditsPerLink && Setup.QueueSlots >= Config.LogicalCreditsPerLink
		&& Setup.ContextRevisionBytes != 0 && Setup.ContextRevisionBytes <= MaxProviderRevisionBytes;
}
ERuntimeStatus PerceptionSceneStatus(EFoliageSceneStatus Status) noexcept
{
	if (Status == EFoliageSceneStatus::AllocationFailure) { return ERuntimeStatus::AllocationFailure; }
	if (Status == EFoliageSceneStatus::Capacity || Status == EFoliageSceneStatus::ByteCapacity || Status == EFoliageSceneStatus::Full) { return ERuntimeStatus::CapacityExceeded; }
	return Status == EFoliageSceneStatus::Ready ? ERuntimeStatus::Ready : ERuntimeStatus::InvalidReplay;
}
}
bool FPerceptionReplaySetup::operator==(const FPerceptionReplaySetup& Other) const noexcept
{
	if (!(Config == Other.Config) || !(Stimulus == Other.Stimulus) || !(Hearing == Other.Hearing) || !(Vision == Other.Vision) || !(Cognition == Other.Cognition) || NavigationManifestCount != Other.NavigationManifestCount
		|| Blackboard != Other.Blackboard || Actions != Other.Actions || HfsmProgramManifestCount != Other.HfsmProgramManifestCount
		|| Planning != Other.Planning || PlanningProgramManifestCount != Other.PlanningProgramManifestCount
		|| InitialNextAgentOrdinal != Other.InitialNextAgentOrdinal || ConditionBundleManifestCount != Other.ConditionBundleManifestCount
		|| VisionProviderCount != Other.VisionProviderCount || VisionProviderCount > VisionProviders.size()
		|| SceneManifestCount != Other.SceneManifestCount || VisionDispatchCount != Other.VisionDispatchCount) { return false; }
	for (std::size_t Index = 0; Index < VisionProviderCount; ++Index)
	{
		const auto& A = VisionProviders[Index]; const auto& B = Other.VisionProviders[Index];
		if (!PerceptionDescriptorEqual(A.Descriptor,B.Descriptor) || A.QueueSlots != B.QueueSlots || A.ContextRevisionBytes != B.ContextRevisionBytes
			|| A.ContextRevisionBytes > A.ContextRevision.size()
			|| !std::equal(A.ContextRevision.begin(),A.ContextRevision.begin()+A.ContextRevisionBytes,B.ContextRevision.begin())) { return false; }
	}
	return true;
}
ERuntimeStatus FRuntimeInstance::BeginPerceptionRecording(FRuntimeOwner Owner) noexcept
{
	FPerceptionOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if ((!State->Stimulus && !State->Vision && !State->Cognition && !State->Blackboard && !State->ConditionBundles && !State->Actions && !State->HfsmPrograms && !State->Planning && !State->PlanningPrograms) || State->Config.Utility.bEnabled || State->Config.Spatial.bEnabled) { return ERuntimeStatus::InvalidReplay; }
	if (State->bPerceptionRecording || State->Admission.Observe().bReplay || !PerceptionPristine(*State)
		|| State->Config.Admission.TraceRecordsPerStream == 0) { return ERuntimeStatus::InvalidTransition; }
	const auto Stimulus = State->Stimulus ? State->Stimulus->GetSeeds() : State->StimulusSeeds;
	const auto Hearing = State->Hearing ? State->Hearing->GetSeeds() : State->HearingSeeds;
	const auto Cognition = State->Cognition ? State->Cognition->GetSeeds() : State->CognitionSeeds;
	const auto Blackboard = State->Blackboard ? State->Blackboard->GetSeeds() : State->BlackboardSeeds;
	const auto Actions = State->Actions ? State->Actions->GetSeeds() : State->ActionsSeeds;
	const auto Planning = State->Planning ? State->Planning->GetSeeds() : State->PlanningSeeds;
	if (!PerceptionSeedsValid(Stimulus,Hearing,State->VisionSeeds,Cognition,Blackboard,Actions,Planning,State->NextAgentOrdinal)) { return ERuntimeStatus::GenerationExhausted; }
	std::array<FVisionProviderSetup,4> Providers{};
	const auto Count = State->Vision ? State->Vision->ProviderCount() : 0;
	if (Count > Providers.size()) { return ERuntimeStatus::InvalidReplay; }
	for (std::uint32_t Index=0;Index<Count;++Index)
	{
		const auto Status=State->Vision->ReadProviderSetup(Index,Providers[Index]);
		if (Status!=ERuntimeStatus::Ready) { return Status; }
	}
	if (State->Vision)
	{
		const auto Status=State->Vision->BeginRecording();
		if (Status!=ERuntimeStatus::Ready) { return Status; }
	}
	State->StimulusSeeds=Stimulus; State->HearingSeeds=Hearing; State->CognitionSeeds=Cognition;
	State->BlackboardSeeds = Blackboard; State->ActionsSeeds = Actions; State->PlanningSeeds = Planning; State->PerceptionInitialNextAgentOrdinal = State->NextAgentOrdinal;
	State->VisionInitialProviders=Providers; State->VisionInitialProviderCount=Count;
	State->PerceptionInitialBudget=State->Config.StageBudget;
	State->bPerceptionRecording=true;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::ReadPerceptionReplaySetup(FRuntimeOwner Owner, FPerceptionReplaySetup& Out) const noexcept
{
	FPerceptionOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->bPerceptionRecording || Lifecycle != ERuntimeLifecycle::Stopped) { return ERuntimeStatus::InvalidTransition; }
	if (State->bRuntimeRecording || State->bRuntimeReplay) { return ERuntimeStatus::InvalidReplay; }
	const auto VisionStage=State->FindStage(VisionStageId);
	if (State->bFoliageVisibilityFailure || State->bNavigationVisibilityFailure || State->bConditionBundleVisibilityFailure || State->bHfsmProgramVisibilityFailure || State->bPlanningProgramVisibilityFailure || (VisionStage!=State->StageCount
		&& State->Stages[VisionStage].Observation.LastStopStatus==ERuntimeStatus::InvalidReplay)) { return ERuntimeStatus::InvalidReplay; }
	FPerceptionReplaySetup Candidate;
	Candidate.Config=State->Config; Candidate.Config.StageBudget=State->PerceptionInitialBudget;
	Candidate.Stimulus=State->StimulusSeeds; Candidate.Hearing=State->HearingSeeds; Candidate.Vision=State->VisionSeeds;
	Candidate.Planning = State->PlanningSeeds; Candidate.PlanningProgramManifestCount = State->PlanningPrograms ? State->PlanningPrograms->PublishedCount() : 0;
	Candidate.Actions = State->ActionsSeeds; Candidate.HfsmProgramManifestCount = State->HfsmPrograms ? State->HfsmPrograms->PublishedCount() : 0;
	Candidate.Blackboard = State->BlackboardSeeds; Candidate.InitialNextAgentOrdinal = State->PerceptionInitialNextAgentOrdinal;
	Candidate.ConditionBundleManifestCount = State->ConditionBundles ? State->ConditionBundles->PublishedCount() : 0;
	Candidate.Cognition=State->CognitionSeeds; Candidate.NavigationManifestCount=State->BeliefNavigation ? State->BeliefNavigation->PublishedCount() : 0;
	Candidate.VisionProviders=State->VisionInitialProviders; Candidate.VisionProviderCount=State->VisionInitialProviderCount;
	Candidate.SceneManifestCount=State->Foliage ? State->Foliage->PublishedCount() : 0;
	Candidate.VisionDispatchCount=State->Vision ? State->Vision->DispatchCount() : 0;
	Out=Candidate;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::PreparePerceptionReplay(FRuntimeOwner Owner, const FPerceptionReplaySetup& Setup,
	std::span<const FAdmissionReplayRecord> Records, std::span<const FAdmissionControlRecord> Controls,
	std::span<const FPerceptionReplayScene> Scenes,std::span<const FFoliageSceneVisibility> Visibility,
	std::span<const FVisionReplayDispatch> Dispatches, std::span<const FPerceptionReplayNavigation> Navigation,
	std::span<const FBeliefNavigationVisibility> NavigationVisibility, std::span<const FPerceptionReplayConditionBundle> ConditionBundles,
	std::span<const FConditionBundleVisibility> ConditionVisibility, std::span<const FPerceptionReplayHfsmProgram> HfsmPrograms,
	std::span<const FHfsmProgramVisibility> HfsmVisibility, std::span<const FPerceptionReplayPlanningProgram> PlanningPrograms,
	std::span<const FPlanningProgramVisibility> PlanningVisibility) noexcept
{
	FPerceptionOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if ((!State->Stimulus && !State->Vision && !State->Cognition && !State->Blackboard && !State->ConditionBundles && !State->Actions && !State->HfsmPrograms && !State->Planning && !State->PlanningPrograms) || State->Config.Utility.bEnabled || State->Config.Spatial.bEnabled
		|| !(Setup.Config==State->Config) || !PerceptionSeedsValid(Setup.Stimulus,Setup.Hearing,Setup.Vision,Setup.Cognition,Setup.Blackboard,Setup.Actions,Setup.Planning,Setup.InitialNextAgentOrdinal)
		|| Setup.VisionProviderCount>Setup.VisionProviders.size() || Setup.VisionProviderCount>State->Config.Vision.MaxProviderLinks
		|| Setup.SceneManifestCount!=Scenes.size() || Setup.VisionDispatchCount!=Dispatches.size()
		|| (!State->Vision && (Setup.VisionProviderCount!=0 || !Dispatches.empty()))
		|| (!State->Foliage && (!Scenes.empty() || !Visibility.empty()))
		|| Setup.NavigationManifestCount != Navigation.size()
		|| (!State->BeliefNavigation && (!Navigation.empty() || !NavigationVisibility.empty()))
		|| Setup.ConditionBundleManifestCount != ConditionBundles.size()
		|| (!State->ConditionBundles && (!ConditionBundles.empty() || !ConditionVisibility.empty()))
		|| Setup.HfsmProgramManifestCount != HfsmPrograms.size()
		|| (!State->HfsmPrograms && (!HfsmPrograms.empty() || !HfsmVisibility.empty()))
		|| Setup.PlanningProgramManifestCount != PlanningPrograms.size()
		|| (!State->PlanningPrograms && (!PlanningPrograms.empty() || !PlanningVisibility.empty()))) { return ERuntimeStatus::InvalidReplay; }
	if (State->bPerceptionRecording || State->Admission.Observe().bReplay || !PerceptionPristine(*State)
		|| (State->Vision && State->Vision->ProviderCount()!=0)
		|| (State->Foliage && (State->Foliage->PublishedCount()!=0 || !State->Foliage.IsUnique()))
		|| (State->BeliefNavigation && (State->BeliefNavigation->PublishedCount()!=0 || !State->BeliefNavigation.IsUnique()))
		|| (State->ConditionBundles && (State->ConditionBundles->PublishedCount()!=0 || !State->ConditionBundles.IsUnique()))
		|| (State->HfsmPrograms && (State->HfsmPrograms->PublishedCount()!=0 || !State->HfsmPrograms.IsUnique()))
		|| (State->PlanningPrograms && (State->PlanningPrograms->PublishedCount()!=0 || !State->PlanningPrograms.IsUnique()))) { return ERuntimeStatus::InvalidTransition; }
	for (const auto& Stream:State->Admission.Streams) { if (Stream.bAttached) { return ERuntimeStatus::InvalidTransition; } }
	const auto StimulusSeed=State->Stimulus ? State->Stimulus->GetSeeds() : State->StimulusSeeds;
	const auto HearingSeed=State->Hearing ? State->Hearing->GetSeeds() : State->HearingSeeds;
	const auto VisionSeed=State->Vision ? State->Vision->GetSeeds() : State->VisionSeeds;
	const auto CognitionSeed=State->Cognition ? State->Cognition->GetSeeds() : State->CognitionSeeds;
	const auto BlackboardSeed = State->Blackboard ? State->Blackboard->GetSeeds() : State->BlackboardSeeds;
	const auto ActionsSeed = State->Actions ? State->Actions->GetSeeds() : State->ActionsSeeds;
	const auto PlanningSeed = State->Planning ? State->Planning->GetSeeds() : State->PlanningSeeds;
	if (Setup.Stimulus.NextFramePin<StimulusSeed.NextFramePin || Setup.Stimulus.NextAmbientControl<StimulusSeed.NextAmbientControl
		|| Setup.Hearing.NextListener<HearingSeed.NextListener || Setup.Hearing.NextResult<HearingSeed.NextResult
		|| Setup.Vision.Kernel.NextSequence<VisionSeed.Kernel.NextSequence || Setup.Vision.Kernel.NextObservation<VisionSeed.Kernel.NextObservation
		|| Setup.Vision.NextProviderIncarnation<VisionSeed.NextProviderIncarnation || Setup.Vision.NextDomainIncarnation<VisionSeed.NextDomainIncarnation
		|| Setup.Cognition.NextAudience<CognitionSeed.NextAudience || Setup.Cognition.NextCue<CognitionSeed.NextCue
		|| Setup.Cognition.NextVisionEvidence<CognitionSeed.NextVisionEvidence || Setup.Blackboard.NextBoard < BlackboardSeed.NextBoard
		|| Setup.Actions.NextMachine < ActionsSeed.NextMachine || Setup.Actions.NextLease < ActionsSeed.NextLease
		|| Setup.Actions.NextInvocation < ActionsSeed.NextInvocation || Setup.Actions.NextEvent < ActionsSeed.NextEvent
		|| Setup.Planning.NextGoal < PlanningSeed.NextGoal || Setup.Planning.NextPlan < PlanningSeed.NextPlan
		|| Setup.InitialNextAgentOrdinal < State->NextAgentOrdinal) { return ERuntimeStatus::InvalidReplay; }
	const auto Builtins=EnabledBuiltinStageCount(State->Config);
	std::uint64_t StopTick=UINT64_MAX;
	for (const auto& Control:Controls)
	{
		if (Control.Kind==EAdmissionControlKind::StageBudget && Control.Budget>UINT32_MAX-Builtins) { return ERuntimeStatus::InvalidReplay; }
		if (Control.Kind==EAdmissionControlKind::Stop) { StopTick=(std::min)(StopTick,Control.Tick); }
	}
	if (Scenes.size()>State->Config.Foliage.MaxRevisions || Visibility.size()>State->FoliageVisibility.capacity()
		|| Dispatches.size()>State->Config.Vision.MaxDispatchRecords) { return ERuntimeStatus::InvalidReplay; }
	std::uint64_t DispatchBytes = 0, LastDispatchTick = 0;
	for (std::size_t Index = 0; Index < Dispatches.size(); ++Index)
	{
		const auto& Entry = Dispatches[Index];
		if (Entry.Record.Outcome > EVisionDispatchOutcome::Closed || Entry.Record.Tick < LastDispatchTick
			|| Entry.Bytes.size() != Entry.Record.ByteCount || Entry.Bytes.size() > State->Config.Vision.ProviderRequestBytes
			|| DispatchBytes > State->Config.Vision.MaxDispatchBytes || Entry.Bytes.size() > State->Config.Vision.MaxDispatchBytes - DispatchBytes)
		{
			return ERuntimeStatus::InvalidReplay;
		}
		for (std::size_t Prior = 0; Prior < Index; ++Prior)
		{
			if (Dispatches[Prior].Record.Key == Entry.Record.Key && Dispatches[Prior].Record.Outcome == EVisionDispatchOutcome::Published)
			{
				return ERuntimeStatus::InvalidReplay;
			}
		}
		DispatchBytes += Entry.Bytes.size(); LastDispatchTick = Entry.Record.Tick;
	}
	std::uint64_t LastTick=0; std::uint32_t Prefix=0;
	for (const auto& Value:Visibility)
	{
		if (Value.Tick<=LastTick || Value.Tick>StopTick || Value.PublishedPrefix<=Prefix || Value.PublishedPrefix>Scenes.size()) { return ERuntimeStatus::InvalidReplay; }
		LastTick=Value.Tick; Prefix=Value.PublishedPrefix;
	}
	for (std::size_t Index=0;Index<Scenes.size();++Index)
	{
		if (Scenes[Index].Key.Id==0 || Scenes[Index].Key.Revision==0 || Scenes[Index].Bytes.empty()
			|| Scenes[Index].Bytes.size()>State->Config.Foliage.SceneLimits.MaxCanonicalBytes) { return ERuntimeStatus::InvalidReplay; }
		for (std::size_t Prior=0;Prior<Index;++Prior) { if (Scenes[Prior].Key==Scenes[Index].Key) { return ERuntimeStatus::InvalidReplay; } }
	}
	if (Navigation.size() > State->Config.BeliefNavigation.MaxRevisions || NavigationVisibility.size() > State->NavigationVisibility.capacity()) { return ERuntimeStatus::InvalidReplay; }
	LastTick = 0; Prefix = 0;
	for (const auto& Value : NavigationVisibility)
	{
		if (Value.Tick <= LastTick || Value.Tick > StopTick || Value.PublishedPrefix <= Prefix || Value.PublishedPrefix > Navigation.size()) { return ERuntimeStatus::InvalidReplay; }
		LastTick = Value.Tick; Prefix = Value.PublishedPrefix;
	}
	for (std::size_t Index = 0; Index < Navigation.size(); ++Index)
	{
		const auto& Entry = Navigation[Index];
		if (!Entry.Key.Id || !Entry.Key.Revision || Entry.Bytes.empty() || Entry.Bytes.size() > State->Config.BeliefNavigation.SnapshotLimits.MaxCanonicalBytes) { return ERuntimeStatus::InvalidReplay; }
		for (std::size_t Prior = 0; Prior < Index; ++Prior) { if (Navigation[Prior].Key.Revision == Entry.Key.Revision) { return ERuntimeStatus::InvalidReplay; } }
	}
	if (ConditionBundles.size() > State->Config.ConditionBundles.MaxRevisions || ConditionVisibility.size() > State->ConditionBundleVisibility.capacity()) { return ERuntimeStatus::InvalidReplay; }
	LastTick = 0; Prefix = 0;
	for (const auto& Value : ConditionVisibility)
	{
		if (Value.Tick <= LastTick || Value.Tick > StopTick || Value.PublishedPrefix <= Prefix || Value.PublishedPrefix > ConditionBundles.size()) { return ERuntimeStatus::InvalidReplay; }
		LastTick = Value.Tick; Prefix = Value.PublishedPrefix;
	}
	std::uint64_t ConditionBytes = 0;
	for (std::size_t Index = 0; Index < ConditionBundles.size(); ++Index)
	{
		const auto& Entry = ConditionBundles[Index]; ConditionVM::FConditionBundleCapacity Capacity;
		if (!Entry.Key.Id || !Entry.Key.Revision || ConditionVM::FConditionBundle::MeasureCanonical(Entry.Bytes, State->Config.ConditionBundles.BundleLimits, Capacity).Status != ConditionVM::EConditionBundleStatus::Ready) { return ERuntimeStatus::InvalidReplay; }
		if (Capacity.ReservedBytes > State->Config.ConditionBundles.MaxRetainedBytes - ConditionBytes) { return ERuntimeStatus::CapacityExceeded; }
		ConditionBytes += Capacity.ReservedBytes;
		for (std::size_t Prior = 0; Prior < Index; ++Prior) { if (ConditionBundles[Prior].Key == Entry.Key) { return ERuntimeStatus::InvalidReplay; } }
	}
	if (HfsmPrograms.size() > State->Config.HfsmPrograms.MaxRevisions || HfsmVisibility.size() > State->HfsmProgramVisibility.capacity()) { return ERuntimeStatus::InvalidReplay; }
	LastTick = 0; Prefix = 0;
	for (const auto& Value : HfsmVisibility)
	{
		if (Value.Tick <= LastTick || Value.Tick > StopTick || Value.PublishedPrefix <= Prefix || Value.PublishedPrefix > HfsmPrograms.size()) { return ERuntimeStatus::InvalidReplay; }
		LastTick = Value.Tick; Prefix = Value.PublishedPrefix;
	}
	std::uint64_t ProgramBytes = 0;
	for (std::size_t Index = 0; Index < HfsmPrograms.size(); ++Index)
	{
		const auto& Entry = HfsmPrograms[Index]; FRuntimeHfsmProgramCapacity Capacity;
		if (!Entry.Key.Id || !Entry.Key.Revision || FRuntimeHfsmProgram::MeasureCanonical(Entry.Bytes, State->Config.HfsmPrograms.ProgramLimits, Capacity).Status != ERuntimeHfsmProgramStatus::Ready) { return ERuntimeStatus::InvalidReplay; }
		if (Capacity.ReservedBytes > State->Config.HfsmPrograms.MaxRetainedBytes - ProgramBytes) { return ERuntimeStatus::CapacityExceeded; }
		ProgramBytes += Capacity.ReservedBytes;
		for (std::size_t Prior = 0; Prior < Index; ++Prior) { if (HfsmPrograms[Prior].Key == Entry.Key) { return ERuntimeStatus::InvalidReplay; } }
	}
	if (PlanningPrograms.size() > State->Config.PlanningPrograms.MaxRevisions || PlanningVisibility.size() > State->PlanningProgramVisibility.capacity())
	{ return ERuntimeStatus::InvalidReplay; }
	LastTick = 0; Prefix = 0;
	for (const auto& Value : PlanningVisibility)
	{
		if (Value.Tick <= LastTick || Value.Tick > StopTick || Value.PublishedPrefix <= Prefix || Value.PublishedPrefix > PlanningPrograms.size())
		{ return ERuntimeStatus::InvalidReplay; }
		LastTick = Value.Tick; Prefix = Value.PublishedPrefix;
	}
	std::uint64_t PlanningBytes = 0;
	for (std::size_t Index = 0; Index < PlanningPrograms.size(); ++Index)
	{
		const auto& Entry = PlanningPrograms[Index]; FRuntimePlanningProgramCapacity Capacity;
		if (!Entry.Key.Id || !Entry.Key.Revision || FRuntimePlanningProgram::MeasureCanonical(Entry.Bytes, State->Config.PlanningPrograms.ProgramLimits, Capacity).Status != EPlanningProgramStatus::Ready)
		{ return ERuntimeStatus::InvalidReplay; }
		if (Capacity.ReservedBytes > State->Config.PlanningPrograms.MaxRetainedBytes - PlanningBytes) { return ERuntimeStatus::CapacityExceeded; }
		PlanningBytes += Capacity.ReservedBytes;
		for (std::size_t Prior = 0; Prior < Index; ++Prior) { if (PlanningPrograms[Prior].Key == Entry.Key) { return ERuntimeStatus::InvalidReplay; } }
	}
	std::uint64_t LaneBytes=0;
	for (std::uint32_t Index=0;Index<Setup.VisionProviderCount;++Index)
	{
		const auto& Provider=Setup.VisionProviders[Index];
		if (!PerceptionProviderValid(Provider,State->Config.Vision)) { return ERuntimeStatus::InvalidReplay; }
		for (std::uint32_t Prior=0;Prior<Index;++Prior) { if (Setup.VisionProviders[Prior].Descriptor.Id==Provider.Descriptor.Id) { return ERuntimeStatus::InvalidReplay; } }
		AITransport::FOwnedMessageLaneConfig Lane;
		Lane.QueueSlots=Provider.QueueSlots; Lane.MaxPayloadBytes=State->Config.Vision.ProviderRequestBytes; Lane.MaxReservedBytes=UINT64_MAX;
		AITransport::FChannelCapacity Measured;
		if (AITransport::FOwnedMessageLane::Measure(Lane,Measured)!=AITransport::ETransportStatus::Success
			|| Measured.ReservedBytes>UINT64_MAX-LaneBytes) { return ERuntimeStatus::InvalidReplay; }
		LaneBytes+=Measured.ReservedBytes;
	}
	const auto OuterBudget=(std::min)(State->Config.MaxReservedBytes,static_cast<std::uint64_t>(std::numeric_limits<std::ptrdiff_t>::max()));
	if (State->Capacity.ReservedBytes>OuterBudget || LaneBytes>OuterBudget-State->Capacity.ReservedBytes
		|| State->Capacity.VisionBytes>State->Config.Vision.MaxReservedBytes || LaneBytes>State->Config.Vision.MaxReservedBytes-State->Capacity.VisionBytes) { return ERuntimeStatus::CapacityExceeded; }
	// All unknown external topology charges are checked before any candidate allocation.
	RuntimeSupport::TShared<FRuntimeFoliageCatalogState> Foliage;
	RuntimeSupport::FBuffer<FFoliageSceneVisibility> CandidateVisibility;
	if (State->Foliage)
	{
		auto Status=PerceptionSceneStatus(FRuntimeFoliageCatalogState::Prepare(State->Config.Foliage,Foliage));
		if (Status!=ERuntimeStatus::Ready) { return Status; }
		if (!CandidateVisibility.TryReserve(State->FoliageVisibility.capacity())) { return ERuntimeStatus::AllocationFailure; }
		CandidateVisibility.resize(Visibility.size()); std::copy(Visibility.begin(),Visibility.end(),CandidateVisibility.begin());
		for (const auto& Scene:Scenes)
		{
			FRuntimeFoliageSceneLease Lease;
			Status=PerceptionSceneStatus(PrepareFoliageScene(Scene.Bytes,State->Config.Foliage.SceneLimits,Lease));
			if (Status!=ERuntimeStatus::Ready) { return Status; }
			if (Lease.GetKey()!=Scene.Key) { return ERuntimeStatus::InvalidReplay; }
			auto Publisher=FRuntimeFoliageCatalogState::MakePublisher(Foliage); FRuntimeFoliageKey Key;
			Status=PerceptionSceneStatus(Publisher.TryPublish(Lease,Key));
			if (Status!=ERuntimeStatus::Ready) { return Status; }
		}
	}
	RuntimeSupport::TShared<FRuntimeBeliefNavigationCatalogState> NavigationCatalog;
	RuntimeSupport::FBuffer<FBeliefNavigationVisibility> CandidateNavigationVisibility;
	if (State->BeliefNavigation)
	{
		const auto Prepared = FRuntimeBeliefNavigationCatalogState::Prepare(State->Config.BeliefNavigation, NavigationCatalog);
		if (Prepared != EBeliefNavigationPublicationStatus::Ready) { return Prepared == EBeliefNavigationPublicationStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidReplay; }
		if (!CandidateNavigationVisibility.TryReserve(State->NavigationVisibility.capacity())) { return ERuntimeStatus::AllocationFailure; }
		CandidateNavigationVisibility.resize(NavigationVisibility.size()); std::copy(NavigationVisibility.begin(), NavigationVisibility.end(), CandidateNavigationVisibility.begin());
		for (const auto& Entry : Navigation)
		{
			Beliefs::FBeliefNavigationLease Lease;
			const auto Decoded = Beliefs::FBeliefNavigationSnapshot::Decode(Entry.Bytes, State->Config.BeliefNavigation.SnapshotLimits, Lease);
			if (Decoded != Beliefs::EBeliefStatus::Ok) { return Decoded == Beliefs::EBeliefStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : Decoded == Beliefs::EBeliefStatus::CapacityExceeded ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidReplay; }
			if (Lease->GetKey() != Entry.Key) { return ERuntimeStatus::InvalidReplay; }
			auto Publisher = FRuntimeBeliefNavigationCatalogState::MakePublisher(NavigationCatalog); Beliefs::FBeliefNavigationKey Key;
			const auto Published = Publisher.TryPublish(Lease, Key);
			if (Published != EBeliefNavigationPublicationStatus::Ready) { return Published == EBeliefNavigationPublicationStatus::ByteCapacity ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidReplay; }
		}
	}
	RuntimeSupport::TShared<FRuntimeConditionBundleCatalogState> ConditionCatalog;
	RuntimeSupport::FBuffer<FConditionBundleVisibility> CandidateConditionVisibility;
	if (State->ConditionBundles)
	{
		const auto Prepared = FRuntimeConditionBundleCatalogState::Prepare(State->Config.ConditionBundles, ConditionCatalog);
		if (Prepared != EConditionBundlePublicationStatus::Ready) { return Prepared == EConditionBundlePublicationStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidReplay; }
		if (!CandidateConditionVisibility.TryReserve(State->ConditionBundleVisibility.capacity())) { return ERuntimeStatus::AllocationFailure; }
		CandidateConditionVisibility.resize(ConditionVisibility.size()); std::copy(ConditionVisibility.begin(), ConditionVisibility.end(), CandidateConditionVisibility.begin());
		for (const auto& Entry : ConditionBundles)
		{
			ConditionVM::FConditionBundleLease Lease;
			const auto Decoded = ConditionVM::FConditionBundle::Decode(Entry.Bytes, State->Config.ConditionBundles.BundleLimits, Lease);
			if (Decoded.Status != ConditionVM::EConditionBundleStatus::Ready) { return Decoded.Status == ConditionVM::EConditionBundleStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidReplay; }
			if (Lease->GetKey() != Entry.Key) { return ERuntimeStatus::InvalidReplay; }
			auto Publisher = FRuntimeConditionBundleCatalogState::MakePublisher(ConditionCatalog); ConditionVM::FConditionBundleKey Key;
			const auto Published = Publisher.TryPublish(Lease, Key);
			if (Published != EConditionBundlePublicationStatus::Ready) { return Published == EConditionBundlePublicationStatus::ByteCapacity ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidReplay; }
		}
	}
	RuntimeSupport::TUnique<FRuntimeBlackboardState> Blackboard;
	if (State->Blackboard)
	{
		Blackboard = RuntimeSupport::TryMakeUnique<FRuntimeBlackboardState>();
		if (!Blackboard) { return ERuntimeStatus::AllocationFailure; }
		const auto Ready = Blackboard->Prepare(State->Config.Blackboard, State->OwnerIdentity, State->DirectoryEpoch, ConditionCatalog, State->Config.BlackboardBindings, Setup.Blackboard);
		if (Ready != ERuntimeStatus::Ready) { return Ready; }
	}
	RuntimeSupport::TShared<FRuntimeHfsmProgramCatalogState> ProgramCatalog;
	RuntimeSupport::FBuffer<FHfsmProgramVisibility> CandidateHfsmVisibility;
	if (State->HfsmPrograms)
	{
		const auto Prepared = FRuntimeHfsmProgramCatalogState::Prepare(State->Config.HfsmPrograms, State->Config.Blackboard.bEnabled, State->Config.ConditionBundles.bEnabled, ProgramCatalog);
		if (Prepared != EHfsmProgramPublicationStatus::Ready) { return Prepared == EHfsmProgramPublicationStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidReplay; }
		if (!CandidateHfsmVisibility.TryReserve(State->HfsmProgramVisibility.capacity())) { return ERuntimeStatus::AllocationFailure; }
		CandidateHfsmVisibility.resize(HfsmVisibility.size()); std::copy(HfsmVisibility.begin(), HfsmVisibility.end(), CandidateHfsmVisibility.begin());
		for (const auto& Entry : HfsmPrograms)
		{
			FRuntimeHfsmProgramLease Lease;
			const auto Decoded = FRuntimeHfsmProgram::Decode(Entry.Bytes, State->Config.HfsmPrograms.ProgramLimits, Lease);
			if (Decoded.Status != ERuntimeHfsmProgramStatus::Ready) { return Decoded.Status == ERuntimeHfsmProgramStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : Decoded.Status == ERuntimeHfsmProgramStatus::CapacityExceeded ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidReplay; }
			if (Lease->GetKey() != Entry.Key) { return ERuntimeStatus::InvalidReplay; }
			auto Publisher = FRuntimeHfsmProgramCatalogState::MakePublisher(ProgramCatalog); FRuntimeHfsmProgramKey Key;
			const auto Published = Publisher.TryPublish(Lease, Key);
			if (Published != EHfsmProgramPublicationStatus::Ready) { return Published == EHfsmProgramPublicationStatus::ByteCapacity ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidReplay; }
		}
	}
	RuntimeSupport::TShared<FRuntimePlanningProgramCatalogState> PlanningCatalog;
	RuntimeSupport::FBuffer<FPlanningProgramVisibility> CandidatePlanningVisibility;
	if (State->PlanningPrograms)
	{
		const auto Prepared = FRuntimePlanningProgramCatalogState::Prepare(State->Config.PlanningPrograms, State->Config.Blackboard.bEnabled, State->Config.ConditionBundles.bEnabled, PlanningCatalog);
		if (Prepared != EPlanningProgramPublicationStatus::Ready)
		{ return Prepared == EPlanningProgramPublicationStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidReplay; }
		if (!CandidatePlanningVisibility.TryReserve(State->PlanningProgramVisibility.capacity())) { return ERuntimeStatus::AllocationFailure; }
		CandidatePlanningVisibility.resize(PlanningVisibility.size());
		std::copy(PlanningVisibility.begin(), PlanningVisibility.end(), CandidatePlanningVisibility.begin());
		for (const auto& Entry : PlanningPrograms)
		{
			FRuntimePlanningProgramLease Lease;
			const auto Decoded = FRuntimePlanningProgram::Decode(Entry.Bytes, State->Config.PlanningPrograms.ProgramLimits, Lease);
			if (Decoded.Status != EPlanningProgramStatus::Ready)
			{ return Decoded.Status == EPlanningProgramStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : Decoded.Status == EPlanningProgramStatus::CapacityExceeded ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidReplay; }
			if (Lease->GetKey() != Entry.Key) { return ERuntimeStatus::InvalidReplay; }
			auto Publisher = FRuntimePlanningProgramCatalogState::MakePublisher(PlanningCatalog); FRuntimePlanningProgramKey Key;
			const auto Published = Publisher.TryPublish(Lease, Key);
			if (Published != EPlanningProgramPublicationStatus::Ready)
			{ return Published == EPlanningProgramPublicationStatus::ByteCapacity ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidReplay; }
		}
	}
	RuntimeSupport::TUnique<FRuntimePlanningState> Planning;
	if (State->Planning)
	{
		Planning = RuntimeSupport::TryMakeUnique<FRuntimePlanningState>();
		if (!Planning) { return ERuntimeStatus::AllocationFailure; }
		const auto Prepared = Planning->Prepare(State->Config.Planning, State->OwnerIdentity, State->DirectoryEpoch, PlanningCatalog, ConditionCatalog, Setup.Planning);
		if (Prepared != ERuntimeStatus::Ready) { return Prepared; }
	}
	RuntimeSupport::TUnique<FRuntimeActionsState> Actions;
	if (State->Actions)
	{
		Actions = RuntimeSupport::TryMakeUnique<FRuntimeActionsState>();
		if (!Actions) { return ERuntimeStatus::AllocationFailure; }
		const auto Prepared = Actions->Prepare(State->Config.Actions, State->OwnerIdentity, State->DirectoryEpoch, ProgramCatalog, ConditionCatalog, Setup.Actions);
		if (Prepared != ERuntimeStatus::Ready) { return Prepared; }
	}
	RuntimeSupport::TUnique<FRuntimeCognitionState> Cognition;
	RuntimeSupport::TUnique<FRuntimeStimulusState> Stimulus;
	RuntimeSupport::TUnique<FRuntimeHearingState> Hearing;
	RuntimeSupport::TUnique<FRuntimeVisionState> Vision;
	ERuntimeStatus Status=ERuntimeStatus::Ready;
	if (State->Stimulus)
	{
		Stimulus=RuntimeSupport::TryMakeUnique<FRuntimeStimulusState>();
		if (!Stimulus) { return ERuntimeStatus::AllocationFailure; }
		Status=Stimulus->Prepare(State->Config.Stimulus,State->OwnerIdentity,State->DirectoryEpoch,State->Config.RateNumerator,State->Config.RateDenominator);
		if (Status!=ERuntimeStatus::Ready) { return Status; }
		Status=Stimulus->SetSeeds(Setup.Stimulus); if (Status!=ERuntimeStatus::Ready) { return Status; }
	}
	if (State->Hearing)
	{
		Hearing=RuntimeSupport::TryMakeUnique<FRuntimeHearingState>();
		if (!Hearing) { return ERuntimeStatus::AllocationFailure; }
		Status=Hearing->Prepare(State->Config.Hearing,State->OwnerIdentity,State->DirectoryEpoch,State->Config.RateNumerator,State->Config.RateDenominator);
		if (Status!=ERuntimeStatus::Ready) { return Status; }
		Status=Hearing->SetSeeds(Setup.Hearing); if (Status!=ERuntimeStatus::Ready) { return Status; }
	}
	if (State->Vision)
	{
		Vision=RuntimeSupport::TryMakeUnique<FRuntimeVisionState>();
		if (!Vision) { return ERuntimeStatus::AllocationFailure; }
		Status=Vision->Prepare(State->Config.Vision,State->OwnerIdentity,State->DirectoryEpoch,State->Config.RateNumerator,State->Config.RateDenominator,Foliage,Setup.Vision);
		if (Status!=ERuntimeStatus::Ready) { return Status; }
		for (std::uint32_t Index=0;Index<Setup.VisionProviderCount;++Index)
		{
			const auto& Provider=Setup.VisionProviders[Index]; FProviderDataLease Context;
			const auto Revision=std::span{Provider.ContextRevision}.first(Provider.ContextRevisionBytes);
			const auto Prepared=FProviderData::Prepare(VisionProviderContextSchema,Revision,{},Context);
			if (Prepared!=EProviderStatus::Ready) { return Prepared==EProviderStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidReplay; }
			Status=Vision->AttachReplayProvider(Provider,std::move(Context));
			if (Status!=ERuntimeStatus::Ready) { return Status; }
		}
		Status=Vision->PrepareReplayDispatches(Dispatches); if (Status!=ERuntimeStatus::Ready) { return Status; }
		if (Vision->ReadDynamicReservedBytes()!=LaneBytes) { return ERuntimeStatus::InvalidReplay; }
	}
	if (State->Cognition)
	{
		Cognition = RuntimeSupport::TryMakeUnique<FRuntimeCognitionState>();
		if (!Cognition) { return ERuntimeStatus::AllocationFailure; }
		Status = Cognition->Prepare(State->Config.Attention, State->Config.Beliefs, State->OwnerIdentity, State->DirectoryEpoch,
			State->Config.RateNumerator, State->Config.RateDenominator, NavigationCatalog, Setup.Cognition);
		if (Status != ERuntimeStatus::Ready) { return Status; }
	}
	Status=State->Admission.PrepareReplay(Records,Controls);
	if (Status!=ERuntimeStatus::Ready) { return Status; }
	// Destroy old children before replacing their borrowed catalog anchors.
	State->Planning.reset();
	State->Actions.reset();
	State->Blackboard.reset(); State->ConditionBundles = std::move(ConditionCatalog); State->Blackboard = std::move(Blackboard);
	State->ConditionBundleVisibility = std::move(CandidateConditionVisibility); State->ConditionBundleVisiblePrefix = 0; State->ConditionBundleVisibilityCursor = 0;
	State->HfsmPrograms = std::move(ProgramCatalog); State->Actions = std::move(Actions);
	State->HfsmProgramVisibility = std::move(CandidateHfsmVisibility); State->HfsmProgramVisiblePrefix = 0; State->HfsmProgramVisibilityCursor = 0;
	State->ActionsSeeds = Setup.Actions;
	State->PlanningPrograms = std::move(PlanningCatalog); State->Planning = std::move(Planning);
	State->PlanningProgramVisibility = std::move(CandidatePlanningVisibility); State->PlanningProgramVisiblePrefix = 0; State->PlanningProgramVisibilityCursor = 0;
	State->PlanningSeeds = Setup.Planning;
	State->BlackboardSeeds = Setup.Blackboard; State->NextAgentOrdinal = Setup.InitialNextAgentOrdinal; State->PerceptionInitialNextAgentOrdinal = Setup.InitialNextAgentOrdinal;
	State->Cognition.reset(); State->BeliefNavigation=std::move(NavigationCatalog); State->Cognition=std::move(Cognition);
	State->NavigationVisibility=std::move(CandidateNavigationVisibility); State->NavigationVisiblePrefix=0; State->NavigationVisibilityCursor=0;
	State->Vision.reset(); State->Foliage=std::move(Foliage); State->Vision=std::move(Vision);
	State->Stimulus=std::move(Stimulus); State->Hearing=std::move(Hearing);
	State->FoliageVisibility=std::move(CandidateVisibility); State->FoliageVisiblePrefix=0; State->FoliageVisibilityCursor=0;
	State->StimulusSeeds=Setup.Stimulus; State->HearingSeeds=Setup.Hearing; State->VisionSeeds=Setup.Vision; State->CognitionSeeds=Setup.Cognition;
	State->VisionInitialProviders=Setup.VisionProviders; State->VisionInitialProviderCount=Setup.VisionProviderCount;
	State->Capacity.VisionBytes+=LaneBytes; State->Capacity.ReservedBytes+=LaneBytes;
	State->PerceptionInitialBudget=Setup.Config.StageBudget;
	State->Admission.StartReplay(*State);
	if (State->Admission.ReplayStopsAt(0)) { Lifecycle=ERuntimeLifecycle::Stopped; }
	return ERuntimeStatus::Ready;
}
}
