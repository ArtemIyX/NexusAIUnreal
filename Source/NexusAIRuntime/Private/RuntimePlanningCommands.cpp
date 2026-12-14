#include "RuntimePlanningData.h"
#include <algorithm>
namespace Nexus::AIRuntime
{
std::uint32_t FRuntimePlanningData::Source(FAgentSourceKey Key, bool Create) noexcept
{
	for (std::uint32_t I = 0; I < Sources.size(); ++I) { if (Sources[I].bUsed && Sources[I].Key == Key) { return I; } }
	if (Create && !bClosed)
	{
		for (std::uint32_t I = 0; I < Sources.size(); ++I) { if (!Sources[I].bUsed) { Sources[I] = {}; Sources[I].Key = Key; Sources[I].bUsed = true; return I; } }
	}
	return NoPlanningIndex;
}
std::uint32_t FRuntimePlanningData::FindGoal(FRuntimePlanningGoalKey Key) const noexcept
{
	for (std::uint32_t I = 0; I < Goals.size(); ++I) { if (Goals[I].bUsed && Goals[I].Key == Key) { return I; } } return NoPlanningIndex;
}
std::uint32_t FRuntimePlanningData::FindGoalIdentity(FAgentLogicalKey Subject, std::uint64_t Id) const noexcept
{
	for (std::uint32_t I = 0; I < Goals.size(); ++I) { if (Goals[I].bUsed && Goals[I].Key.Subject == Subject && Goals[I].Key.Id == Id) { return I; } } return NoPlanningIndex;
}
FRuntimePlanningReply FRuntimePlanningData::Command(FStageContext& Context, FAgentSourceKey Requester, FRuntimeRequestKey Request, const FRuntimePlanningCommand& C, bool& OutPending) noexcept
{
	OutPending = false; FRuntimePlanningReply R; R.Kind = C.Kind; R.Tick = Tick;
	if (C.Kind == ERuntimePlanningCommand::ReadCounters) { R.Counters = Counters; return R; }
	auto Subject = C.Subject; if (Subject == FAgentLogicalKey{}) { Subject = C.Goal.Subject; } if (Subject == FAgentLogicalKey{}) { Subject = C.Plan.Goal.Subject; }
	if (C.Kind == ERuntimePlanningCommand::RegisterSubject && Subject.Source == FAgentSourceKey{}) { Subject.Source = Requester; } R.Subject = Subject;
	if (Subject.Source != Requester) { R.Disposition = EPlanningDisposition::Forbidden; return R; }
	if (C.Kind == ERuntimePlanningCommand::RegisterSubject)
	{
		std::uint32_t Slot = 0; FAgentLogicalKey Key; const auto Status = Owner->PreflightSubject(Context, {Requester, Subject.Id}, Key, Slot);
		if (Status != ERuntimeStatus::Ready)
		{
			if (Status == ERuntimeStatus::DuplicateAgent) { R.Subject = Key; R.Disposition = EPlanningDisposition::DuplicateSubject; }
			else { R.Disposition = Status == ERuntimeStatus::GenerationExhausted ? EPlanningDisposition::IdentityExhausted : Status == ERuntimeStatus::InvalidConfiguration ? EPlanningDisposition::InvalidValue : EPlanningDisposition::Capacity; } return R;
		}
		if (Source(Requester, true) == NoPlanningIndex) { R.Disposition = EPlanningDisposition::Capacity; return R; }
		Owner->CommitSubject(Context, Slot, {Requester, Subject.Id}, R.Subject); bPristine = false; return R;
	}
	if (Owner->ValidateSubject(Context, Subject) != ERuntimeStatus::Ready) { R.Disposition = EPlanningDisposition::StaleSubject; return R; }
	if (C.Kind == ERuntimePlanningCommand::RemoveSubject) { static_cast<void>(Owner->RemoveSubject(Context, Subject)); bPristine = false; return R; }
	auto Target = C.Goal; if (Target == FRuntimePlanningGoalKey{}) { Target = C.Plan.Goal; }
	if ((Target.Subject != FAgentLogicalKey{} && Target.Subject != Subject) || (C.Plan.Generation && C.Plan.Goal != Target)) { R.Disposition = EPlanningDisposition::InvalidValue; return R; }
	const auto Existing = FindGoal(Target);
	if (C.Kind == ERuntimePlanningCommand::SetGoal || C.Kind == ERuntimePlanningCommand::ReplaceGoal)
	{
		if (!C.Goal.Id || C.ExpectedEpoch || (C.Kind == ERuntimePlanningCommand::SetGoal && C.Goal.Incarnation)) { R.Disposition = EPlanningDisposition::InvalidValue; return R; }
		if (C.Kind == ERuntimePlanningCommand::ReplaceGoal && Existing == NoPlanningIndex) { R.Disposition = EPlanningDisposition::StaleGoal; return R; }
		if (C.Kind == ERuntimePlanningCommand::SetGoal)
		{
			const auto Duplicate = FindGoalIdentity(Subject, C.Goal.Id);
			if (Duplicate != NoPlanningIndex) { R.Disposition = EPlanningDisposition::DuplicateGoal; R.Goal = Goals[Duplicate].Key; R.Value = Goals[Duplicate].Current; return R; }
		}
		FRuntimePlanningProgramLease Program;
		if (Programs->Find(C.Program, VisiblePrefix, Program) != EPlanningProgramPublicationStatus::Ready) { R.Disposition = EPlanningDisposition::UnknownProgram; return R; }
		if ((Program->GetKind() == EPlanningProgramKind::Goap && !Config.bGoapEnabled) || (Program->GetKind() == EPlanningProgramKind::Htn && !Config.bHtnEnabled)) { R.Disposition = EPlanningDisposition::Unsupported; return R; }
		const auto Allowed = Program->GetStats().AllowedFacts;
		if (Program->GetKind() == EPlanningProgramKind::Goap)
		{
			if ((C.GoapGoal.RequiredTrue & C.GoapGoal.RequiredFalse) || ((C.GoapGoal.RequiredTrue | C.GoapGoal.RequiredFalse) & ~Allowed) || C.HtnRoot.Index != HTN::InvalidHtnIndex) { R.Disposition = EPlanningDisposition::InvalidGoal; return R; }
		}
		else if (!Program->Data->Htn.IsValidTask(C.HtnRoot) || C.GoapGoal.RequiredTrue || C.GoapGoal.RequiredFalse) { R.Disposition = EPlanningDisposition::InvalidGoal; return R; }
		std::uint32_t Slot = Existing, Count = 0;
		for (std::uint32_t I = 0; I < Goals.size(); ++I) { Count += Goals[I].bUsed && Goals[I].Key.Subject.Source == Requester; if (Slot == NoPlanningIndex && !Goals[I].bUsed) { Slot = I; } }
		if (Slot == NoPlanningIndex || (C.Kind == ERuntimePlanningCommand::SetGoal && Count >= Config.MaxGoalsPerSource)) { R.Disposition = EPlanningDisposition::Capacity; return R; }
		if (Seeds.NextGoal == UINT64_MAX) { R.Disposition = EPlanningDisposition::IdentityExhausted; return R; }
		ConditionVM::FConditionBundleLease BoundConditions;
		if (Program->GetStats().bUsesBoards)
		{
			if (Owner->ResolveConditions(Context, Program->Data->ConditionKey, BoundConditions) != EPlanningDisposition::Ready ||
				!std::equal(Program->Data->ConditionBytes().begin(), Program->Data->ConditionBytes().end(), BoundConditions->GetCanonicalBytes().begin(), BoundConditions->GetCanonicalBytes().end()) ||
				Owner->ValidateFactContext(Context, Requester, C.AgentBoard, C.SquadBoard, BoundConditions, Program->Data->Bindings) != EBlackboardDisposition::Ready) { R.Disposition = EPlanningDisposition::InvalidBinding; return R; }
		}
		else if (C.AgentBoard != FRuntimeBoardKey{} || C.SquadBoard != FRuntimeBoardKey{}) { R.Disposition = EPlanningDisposition::InvalidBinding; return R; }
		if (Source(Requester, true) == NoPlanningIndex) { R.Disposition = EPlanningDisposition::Capacity; return R; }
		if (Existing != NoPlanningIndex) { Invalidate(Existing, EPlanningInvalidation::GoalChanged, true); }
		auto& G = Goals[Slot]; G = {}; G.bUsed = true; G.Program = std::move(Program); G.Conditions = std::move(BoundConditions);
		G.Key = {Subject, C.Goal.Id, Seeds.NextGoal++}; G.GoapGoal = C.GoapGoal; G.HtnRoot = C.HtnRoot;
		for (const auto& B : G.Program->Data->Bindings)
		{
			if (B.Role == EPlanningBoardRole::Agent) { G.Agent = C.AgentBoard; } else { G.Squad = C.SquadBoard; }
		}
		G.RelevantMask = G.Program->GetStats().ReferencedFacts | C.GoapGoal.RequiredTrue | C.GoapGoal.RequiredFalse;
		G.Current.Key.Goal = G.Key; G.Current.Program = G.Program->GetKey(); G.Current.Kind = G.Program->GetKind(); G.Current.RelevantMask = G.RelevantMask;
		R.Goal = G.Key; R.Value = G.Current; bPristine = false; return R;
	}
	if (Existing == NoPlanningIndex || Goals[Existing].Key.Subject != Subject) { R.Disposition = EPlanningDisposition::StaleGoal; return R; }
	auto& G = Goals[Existing]; R.Goal = G.Key;
	if (C.Kind == ERuntimePlanningCommand::RemoveGoal) { Invalidate(Existing, EPlanningInvalidation::GoalChanged, true); bPristine = false; return R; }
	if (C.Kind == ERuntimePlanningCommand::ReadPlan)
	{
		if (C.Plan.Generation && C.Plan != G.Current.Key) { R.Disposition = EPlanningDisposition::StalePlan; return R; } R.Value = G.Current; return R;
	}
	if (C.Kind == ERuntimePlanningCommand::CancelPlan)
	{
		if (!C.Plan.Generation || C.Plan != G.Current.Key) { R.Disposition = EPlanningDisposition::StalePlan; return R; }
		Invalidate(Existing, EPlanningInvalidation::Cancelled, false); R.Value = G.Current; bPristine = false; return R;
	}
	if (C.Kind != ERuntimePlanningCommand::Plan) { R.Disposition = EPlanningDisposition::Unsupported; return R; }
	if (G.Pending != NoPlanningIndex) { R.Disposition = EPlanningDisposition::Busy; R.Value = G.Current; return R; }
	if (C.Plan.Generation || (C.TrueBits & ~G.Program->GetStats().AllowedFacts) || (G.Program->GetStats().bUsesBoards && (C.TrueBits || C.ValidBits != UINT64_MAX))) { R.Disposition = EPlanningDisposition::InvalidValue; return R; }
	if (Seeds.NextPlan == UINT64_MAX || Counters.Accepted == UINT64_MAX) { R.Disposition = EPlanningDisposition::IdentityExhausted; return R; }
	std::uint32_t Job = 0; while (Job < Jobs.size() && Jobs[Job].bUsed) { ++Job; }
	if (Job == Jobs.size()) { R.Disposition = EPlanningDisposition::Capacity; return R; }
	auto& J = Jobs[Job]; J = {}; J.bUsed = true; J.Request = Request; J.Goal = G.Key; J.Plan = {G.Key, Seeds.NextPlan++}; J.ExpectedEpoch = C.ExpectedEpoch;
	J.TrueBits = C.TrueBits; J.ValidBits = C.ValidBits & G.Program->GetStats().AllowedFacts;
	G.Pending = Job; G.bHasCapture = false; G.Current = {}; G.Current.Key = J.Plan; G.Current.Program = G.Program->GetKey(); G.Current.Kind = G.Program->GetKind(); G.Current.RelevantMask = G.RelevantMask; G.Current.Disposition = EPlanningDisposition::Pending;
	++Counters.Accepted; bPristine = false; OutPending = true; R.Disposition = EPlanningDisposition::Pending; R.Value = G.Current; return R;
}
}
