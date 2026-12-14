#include "RuntimeInstanceState.h"

namespace Nexus::AIRuntime
{
void FInstanceState::ArmStop() noexcept
{
	StopDiagnostics = {};
	StopStatus = ERuntimeStatus::Ready;
	bStopArmed = true;
	for (std::size_t Index = 0; Index < StageCount; ++Index) { Stages[Index].Observation.LastStopStatus = ERuntimeStatus::Ready; }
}

ERuntimeStatus FInstanceState::StopInstance(std::uint64_t Tick, bool bRecordControl) noexcept
{
	if (!bStopArmed) { return StopStatus; }
	bStopArmed = false;
	const auto PlanningStop = Planning ? Planning->Shutdown(Tick) : ERuntimeStatus::Ready;
	if (PlanningPrograms) { PlanningPrograms->Close(); }
	if (Actions) { Actions->BeginShutdown(); }
	Admission.CloseIngress();
	if (Utility)
	{
		Utility->Catalog->Close();
		if (Utility->Captures) { Utility->Captures->Clear(); }
	}
	if (Spatial) { Spatial->Stop(Tick); }
	if (Stimulus) { Stimulus->Shutdown(); }
	if (Hearing) { Hearing->Shutdown(); }
	if (Foliage) { Foliage->Close(); }
	const auto VisionStop = Vision ? Vision->Shutdown(Tick) : ERuntimeStatus::Ready;
	if (BeliefNavigation) { BeliefNavigation->Close(); }
	const auto CognitionStop = Cognition ? Cognition->Shutdown(Tick) : ERuntimeStatus::Ready;
	const auto ActionsStop = Actions ? Actions->Shutdown(Tick) : ERuntimeStatus::Ready;
	if (HfsmPrograms) { HfsmPrograms->Close(); }
	if (ConditionBundles) { ConditionBundles->Close(); }
	const auto BlackboardStop = Blackboard ? Blackboard->Shutdown(Tick) : ERuntimeStatus::Ready;
	if (OwnedRegistry) { OwnedRegistry->Shutdown(); bOwnedRegistryStopped = true; }
	// Prepared topological order is deterministic; hooks may not borrow another stage's state or depend on its stop order.
	for (std::size_t Position = 0; Position < StageCount; ++Position)
	{
		FInstanceStageSlot& Stage = Stages[Order[Position]];
		ERuntimeStatus Status = Stage.Stage->StopForInstance();
		if (Stage.Definition.Id == SpatialStageId && Spatial && Spatial->bDispatchMismatch) { Status = ERuntimeStatus::InvalidReplay; }
		if (Stage.Definition.Id == PlanningStageId && PlanningStop != ERuntimeStatus::Ready) { Status = PlanningStop; }
		if (Stage.Definition.Id == ActionsStageId && ActionsStop != ERuntimeStatus::Ready) { Status = ActionsStop; }
		if (Stage.Definition.Id == BlackboardStageId && BlackboardStop != ERuntimeStatus::Ready) { Status = BlackboardStop; }
		if (Stage.Definition.Id == VisionStageId && VisionStop != ERuntimeStatus::Ready) { Status = VisionStop; }
		if ((Stage.Definition.Id == AttentionStageId || Stage.Definition.Id == BeliefsStageId) && CognitionStop != ERuntimeStatus::Ready) { Status = CognitionStop; }
		Stage.Observation.LastStopStatus = Status;
		if (Status != ERuntimeStatus::Ready)
		{
			++StopDiagnostics.FailureCount;
			if (StopDiagnostics.FirstFailure == ERuntimeStatus::Ready)
			{
				StopDiagnostics.FirstFailure = Status;
				StopDiagnostics.FirstStageId = Stage.Definition.Id;
			}
			StopStatus = ERuntimeStatus::StageShutdownFailure;
		}
	}
	StopDiagnostics.AdmissionStatus = Admission.DrainForStop(*this, Tick, bRecordControl);
	if (StopDiagnostics.AdmissionStatus != ERuntimeStatus::Ready)
	{
		++StopDiagnostics.FailureCount;
		if (StopDiagnostics.FirstFailure == ERuntimeStatus::Ready)
		{
			StopDiagnostics.FirstFailure = StopDiagnostics.AdmissionStatus;
			StopStatus = ERuntimeStatus::AdmissionFailure;
		}
	}
	return StopStatus;
}
}
