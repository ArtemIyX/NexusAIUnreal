#include "RuntimeReplayCandidate.h"
#include "RuntimeCompleteReplayPolicy.h"
#include <algorithm>
#include <limits>
namespace Nexus::AIRuntime
{
namespace RuntimeReplayValidationDetail
{
bool SeedFloor(const FInstanceState& State, const FRuntimeReplayInitialSeeds& S) noexcept
{
	const auto Stimulus = State.Stimulus ? State.Stimulus->GetSeeds() : State.StimulusSeeds;
	const auto Hearing = State.Hearing ? State.Hearing->GetSeeds() : State.HearingSeeds;
	const auto Vision = State.Vision ? State.Vision->GetSeeds() : State.VisionSeeds;
	const auto Cognition = State.Cognition ? State.Cognition->GetSeeds() : State.CognitionSeeds;
	const auto Blackboard = State.Blackboard ? State.Blackboard->GetSeeds() : State.BlackboardSeeds;
	const auto Actions = State.Actions ? State.Actions->GetSeeds() : State.ActionsSeeds;
	const auto Planning = State.Planning ? State.Planning->GetSeeds() : State.PlanningSeeds;
	return S.NextAgentOrdinal >= State.NextAgentOrdinal && S.NextUtilityCaptureOrdinal >= (State.Utility && State.Utility->Captures ? State.Utility->Captures->NextOrdinal : 1) &&
		S.NextSpatialTileIncarnation >= State.NextSpatialTileIncarnation && S.NextSpatialProviderIncarnation >= (State.Spatial ? State.Spatial->Ledger.ReadNextIncarnation() : State.NextSpatialProviderIncarnation) &&
		S.NextSpatialPinOrdinal >= (State.Spatial ? State.Spatial->NextPin : State.NextSpatialPinOrdinal) && S.NextSpatialQueryIncarnation >= (State.Spatial && State.Spatial->Queries ? State.Spatial->Queries->NextIncarnation : State.NextSpatialQueryIncarnation) &&
		S.Stimulus.NextFramePin >= Stimulus.NextFramePin && S.Stimulus.NextAmbientControl >= Stimulus.NextAmbientControl && S.Hearing.NextListener >= Hearing.NextListener && S.Hearing.NextResult >= Hearing.NextResult &&
		S.Vision.Kernel.NextSequence >= Vision.Kernel.NextSequence && S.Vision.Kernel.NextObservation >= Vision.Kernel.NextObservation && S.Vision.NextProviderIncarnation >= Vision.NextProviderIncarnation && S.Vision.NextDomainIncarnation >= Vision.NextDomainIncarnation &&
		S.Cognition.NextAudience >= Cognition.NextAudience && S.Cognition.NextCue >= Cognition.NextCue && S.Cognition.NextVisionEvidence >= Cognition.NextVisionEvidence && S.Blackboard.NextBoard >= Blackboard.NextBoard &&
		S.Actions.NextMachine >= Actions.NextMachine && S.Actions.NextLease >= Actions.NextLease && S.Actions.NextInvocation >= Actions.NextInvocation && S.Actions.NextEvent >= Actions.NextEvent &&
		S.Planning.NextGoal >= Planning.NextGoal && S.Planning.NextPlan >= Planning.NextPlan;
}
bool Pristine(const FInstanceState& S) noexcept
{
	if (S.Clock.Observe().Tick || S.bRuntimeRecording || S.bRuntimeReplay || S.bPerceptionRecording || S.Admission.Observe().bReplay || (S.Utility && (S.Utility->IsManaged() || !S.Utility->Catalog.IsUnique())) ||
		(S.Spatial && (S.Spatial->IsManaged() || S.Spatial->HasExternalReferences() || S.Spatial->Setup.Providers)) ||
		(S.Stimulus && !S.Stimulus->IsPristine()) || (S.Hearing && !S.Hearing->IsPristine()) || (S.Vision && (!S.Vision->IsPristine() || S.Vision->ProviderCount())) ||
		(S.Cognition && !S.Cognition->IsPristine()) || (S.Blackboard && !S.Blackboard->IsPristine()) || (S.Actions && !S.Actions->IsPristine()) || (S.Planning && !S.Planning->IsPristine()) ||
		(S.Foliage && (S.Foliage->PublishedCount() || !S.Foliage.IsUnique())) || (S.BeliefNavigation && (S.BeliefNavigation->PublishedCount() || !S.BeliefNavigation.IsUnique())) ||
		(S.ConditionBundles && (S.ConditionBundles->PublishedCount() || !S.ConditionBundles.IsUnique())) || (S.HfsmPrograms && (S.HfsmPrograms->PublishedCount() || !S.HfsmPrograms.IsUnique())) ||
		(S.PlanningPrograms && (S.PlanningPrograms->PublishedCount() || !S.PlanningPrograms.IsUnique()))) { return false; }
	for (const auto& A : S.Agents) { if (A.bOccupied) { return false; } }
	for (const auto& R : S.Admission.Streams) { if (R.bAttached) { return false; } }
	if (S.Utility && S.Utility->Captures) { for (const auto& C : S.Utility->Captures->Slots) { if (C.bOccupied) { return false; } } }
	if (S.Spatial)
	{
		for (const auto& T : S.Spatial->Tiles) { if (T.bUsed) { return false; } }
		if (S.Spatial->Queries) { for (const auto& Q : S.Spatial->Queries->Slots) { if (Q.bUsed) { return false; } } }
	}
	return true;
}
ERuntimeStatus ValidateUtility(const FInstanceState& State, const FRuntimeReplaySetup&, const FRuntimeReplayInputsView& Inputs, std::uint64_t StopTick) noexcept
{
	if (!State.Utility) { return Inputs.UtilityRevisions.empty() && Inputs.UtilityVisibility.empty() ? ERuntimeStatus::Ready : ERuntimeStatus::InvalidReplay; }
	if (Inputs.UtilityRevisions.size() > State.Config.Utility.Catalog.MaxRevisions || Inputs.UtilityVisibility.size() > State.Utility->Visibility.size()) { return ERuntimeStatus::InvalidReplay; }
	std::uint64_t LastTick = 0; std::uint32_t Prefix = 0;
	for (const auto& V : Inputs.UtilityVisibility)
	{
		if (V.Tick <= LastTick || V.Tick > StopTick || V.PublishedPrefix <= Prefix || V.PublishedPrefix > Inputs.UtilityRevisions.size()) { return ERuntimeStatus::InvalidReplay; }
		LastTick = V.Tick; Prefix = V.PublishedPrefix;
	}
	std::uint64_t Retained = 0;
	for (std::size_t I = 0; I < Inputs.UtilityRevisions.size(); ++I)
	{
		const auto& R = Inputs.UtilityRevisions[I]; Utility::FUtilityRuntimeProfileCapacity Capacity;
		if (!R.Key.Profile || !R.Key.Revision || Utility::FUtilityRuntimeProfile::MeasureScalarCanonical(R.CanonicalBytes, Capacity)) { return ERuntimeStatus::InvalidReplay; }
		if (Retained > State.Config.Utility.Catalog.MaxRetainedProfileBytes || Capacity.ReservedBytes > State.Config.Utility.Catalog.MaxRetainedProfileBytes - Retained) { return ERuntimeStatus::CapacityExceeded; }
		Retained += Capacity.ReservedBytes;
		for (std::size_t P = 0; P < I; ++P) { if (Inputs.UtilityRevisions[P].Key == R.Key) { return ERuntimeStatus::InvalidReplay; } }
	}
	return ERuntimeStatus::Ready;
}
}
ERuntimeStatus ValidateRuntimeReplay(const FInstanceState& State, const FRuntimeReplaySetup& Setup, const FRuntimeReplayInputsView& Inputs) noexcept
{
	using namespace RuntimeReplayValidationDetail;
	if (!(Setup.Config == State.Config) || !RuntimeCompleteReplayPolicy::SeedsValid(Setup.Seeds, State.Config.Spatial.bEnabled) || !SeedFloor(State, Setup.Seeds)) { return ERuntimeStatus::InvalidReplay; }
	if (!Pristine(State)) { return ERuntimeStatus::InvalidTransition; }
	const auto& T = Setup.Topology;
	if (T.UtilityRevisionCount != Inputs.UtilityRevisions.size() || T.SpatialSourceCount != Inputs.SpatialSources.size() || T.SpatialExposureCount != Inputs.SpatialExposures.size() || T.SceneCount != Inputs.Scenes.size() ||
		T.NavigationCount != Inputs.Navigation.size() || T.ConditionBundleCount != Inputs.ConditionBundles.size() || T.HfsmProgramCount != Inputs.HfsmPrograms.size() || T.PlanningProgramCount != Inputs.PlanningPrograms.size() ||
		T.SpatialDispatchCount != Inputs.SpatialDispatches.size() || T.VisionDispatchCount != Inputs.VisionDispatches.size() || T.SpatialProviderCount > T.SpatialProviders.size() || T.VisionProviderCount > T.VisionProviders.size()) { return ERuntimeStatus::InvalidReplay; }
	const auto& A = State.Config.Admission;
	if (Inputs.AdmissionRecords.size() > A.MaxReplayRecords || Inputs.Controls.size() > std::uint64_t(A.MaxBudgetControls) + A.MaxReplayRecords + A.MaxStreams + 1) { return ERuntimeStatus::CapacityExceeded; }
	for (const auto& R : Inputs.AdmissionRecords)
	{
		if (R.Record.RequestBytes != R.Request.size() || R.Record.ReplyBytes != R.Reply.size() || R.Record.InputSnapshotBytes != R.InputSnapshot.size() || R.Record.ReplySnapshotBytes != R.ReplySnapshot.size() ||
			R.Request.size() > A.MaxRequestBytes || R.Reply.size() > A.MaxReplyBytes || R.InputSnapshot.size() > A.MaxSnapshotBytes || R.ReplySnapshot.size() > A.MaxSnapshotBytes) { return ERuntimeStatus::InvalidReplay; }
	}
	const auto Builtins = EnabledBuiltinStageCount(State.Config); if (Setup.Config.StageBudget > UINT32_MAX - Builtins) { return ERuntimeStatus::InvalidReplay; }
	std::uint64_t StopTick = UINT64_MAX; bool Stopped = false;
	for (const auto& C : Inputs.Controls)
	{
		if (C.Kind > EAdmissionControlKind::Stop || (C.Kind == EAdmissionControlKind::StageBudget && C.Budget > UINT32_MAX - Builtins)) { return ERuntimeStatus::InvalidReplay; }
		if (C.Kind == EAdmissionControlKind::Stop) { if (Stopped) { return ERuntimeStatus::InvalidReplay; } Stopped = true; StopTick = C.Tick; }
	}
	if (!Stopped) { return ERuntimeStatus::InvalidReplay; }
	const auto UtilityStatus = RuntimeReplayValidationDetail::ValidateUtility(State, Setup, Inputs, StopTick); if (UtilityStatus != ERuntimeStatus::Ready) { return UtilityStatus; }
	const auto SpatialStatus = RuntimeReplaySpatial::Validate(State, Setup, Inputs, StopTick); if (SpatialStatus != ERuntimeStatus::Ready) { return SpatialStatus; }
	std::uint64_t VisionBytes = 0; return RuntimeReplayPerception::Validate(State, Setup, Inputs, StopTick, VisionBytes);
}
}
