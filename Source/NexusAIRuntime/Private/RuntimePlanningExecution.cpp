#include "RuntimePlanningData.h"
#include "AIRuntime/RuntimePlanningProtocol.h"
#include "Goap/GoapPlanner.h"
#include "Htn/HtnPlanner.h"
#include <algorithm>
namespace Nexus::AIRuntime
{
namespace RuntimePlanningExecution
{
bool Present(std::span<const FRuntimeRequestView> Requests, FRuntimeRequestKey Key) noexcept
{
	for (const auto& R : Requests) { if (R.Key == Key) { return true; } } return false;
}
}
void FRuntimePlanningData::Finish(std::uint32_t Index, const FRuntimePlanningPlanValue& Value) noexcept
{
	auto& J = Jobs[Index]; J.Terminal = Value; J.bTerminal = true;
	const auto G = FindGoal(J.Goal); if (G != NoPlanningIndex && Goals[G].Pending == Index) { Goals[G].Pending = NoPlanningIndex; }
}
void FRuntimePlanningData::Invalidate(std::uint32_t Index, EPlanningInvalidation Reason, bool Remove) noexcept
{
	auto& G = Goals[Index]; if (!G.bUsed) { return; }
	if (G.Current.Disposition != EPlanningDisposition::Cancelled && G.Current.Disposition != EPlanningDisposition::Invalidated)
	{
		const bool Cancelled = Reason == EPlanningInvalidation::Cancelled || Reason == EPlanningInvalidation::Shutdown || Reason == EPlanningInvalidation::GoalChanged || Reason == EPlanningInvalidation::SubjectRemoved || Reason == EPlanningInvalidation::SourceClosed;
		G.Current.Disposition = Cancelled ? EPlanningDisposition::Cancelled : EPlanningDisposition::Invalidated;
		G.Current.Invalidation = Reason; G.Current.CompletedTick = Tick;
		if (G.Current.Key.Generation) { if (Cancelled) { ++Counters.Cancelled; } else { ++Counters.Invalidated; } }
	}
	G.bHasCapture = false;
	if (G.Pending != NoPlanningIndex) { Finish(G.Pending, G.Current); }
	if (Remove) { G = {}; }
}
void FRuntimePlanningData::RemoveSubject(FAgentLogicalKey Subject) noexcept
{
	for (std::uint32_t G = 0; G < Goals.size(); ++G) { if (Goals[G].bUsed && Goals[G].Key.Subject == Subject) { Invalidate(G, EPlanningInvalidation::SubjectRemoved, true); } }
}
void FRuntimePlanningData::Validate(FStageContext& Context) noexcept
{
	for (std::uint32_t I = 0; I < Goals.size(); ++I)
	{
		auto& G = Goals[I]; if (!G.bUsed) { continue; }
		if (Owner->ValidateSubject(Context, G.Key.Subject) != ERuntimeStatus::Ready) { Invalidate(I, EPlanningInvalidation::SubjectRemoved, true); continue; }
		if (!G.Program->GetStats().bUsesBoards) { continue; }
		if (!G.bHasCapture)
		{
			if (Owner->ValidateFactContext(Context, G.Key.Subject.Source, G.Agent, G.Squad, G.Conditions, G.Program->Data->Bindings) != EBlackboardDisposition::Ready) { Invalidate(I, EPlanningInvalidation::StaleBoard, false); } continue;
		}
		FRuntimePlanningFactSnapshot Current;
		const auto Status = Owner->CaptureFacts(Context, G.Key.Subject.Source, G.Agent, G.Squad, G.Conditions, G.Program->Data->Bindings, 0, Current);
		if (Status != EBlackboardDisposition::Ready) { Invalidate(I, Status == EBlackboardDisposition::StaleBoard ? EPlanningInvalidation::StaleBoard : EPlanningInvalidation::BindingChanged, false); continue; }
		if (((Current.TrueBits ^ G.Current.Facts.TrueBits) | (Current.ValidBits ^ G.Current.Facts.ValidBits)) & G.RelevantMask) { Invalidate(I, EPlanningInvalidation::SelectedFacts, false); }
	}
}
void FRuntimePlanningData::Search(FStageContext& Context, std::uint32_t Index) noexcept
{
	auto& G = Goals[Index]; const auto Job = G.Pending; if (Job == NoPlanningIndex) { return; } auto& J = Jobs[Job];
	const auto S = Source(G.Key.Subject.Source, false); if (S == NoPlanningIndex) { return; }
	if (Attempts >= Config.AttemptsPerTick || Sources[S].Attempts >= Config.AttemptsPerSource) { ++Counters.Deferred; return; }
	FRuntimePlanningPlanValue V = G.Current; V.CompletedTick = Tick;
	if (Counters.Attempts == UINT64_MAX) { V.Disposition = EPlanningDisposition::IdentityExhausted; G.Current = V; Finish(Job, V); return; }
	++Attempts; ++Sources[S].Attempts; ++Counters.Attempts;
	if (Sources[S].Attempts == 1) { Sources[S].NextGoal = (Index + 1) % static_cast<std::uint32_t>(Goals.size()); }
	if (Attempts == 1) { NextSource = (S + 1) % static_cast<std::uint32_t>(Sources.size()); }
	if (G.Program->GetStats().bUsesBoards)
	{
		const auto Status = Owner->CaptureFacts(Context, G.Key.Subject.Source, G.Agent, G.Squad, G.Conditions, G.Program->Data->Bindings, J.ExpectedEpoch, V.Facts);
		if (Status != EBlackboardDisposition::Ready)
		{
			V.Disposition = Status == EBlackboardDisposition::StaleRevision ? EPlanningDisposition::StaleRevision : EPlanningDisposition::InvalidBinding; G.Current = V; Finish(Job, V); return;
		}
	}
	else
	{
		if (J.ExpectedEpoch) { V.Disposition = EPlanningDisposition::StaleRevision; G.Current = V; Finish(Job, V); return; }
		V.Facts = {}; V.Facts.TrueBits = J.TrueBits; V.Facts.ValidBits = J.ValidBits; V.Facts.BindingMask = G.Program->GetStats().AllowedFacts; V.Facts.CaptureTick = Tick;
	}
	G.bHasCapture = true;
	if ((V.Facts.ValidBits & G.RelevantMask) != G.RelevantMask) { V.Disposition = EPlanningDisposition::FactsUnavailable; G.Current = V; Finish(Job, V); return; }
	if (G.Program->GetKind() == EPlanningProgramKind::Goap)
	{
		GOAP::FGoapRequest Request; Request.AllowedFacts = G.Program->GetStats().AllowedFacts; Request.InitialState = V.Facts.TrueBits; Request.Goal = G.GoapGoal;
		Request.Actions = G.Program->Data->Goap.GetActions(); Request.Limits = {Config.GoapMaxDepth, Config.GoapNodes, Config.GoapMaxCost};
		const auto Result = GOAP::FGoapPlanner::Plan(Request, Goap, std::span{GoapSteps}.first(Config.MaxPlanSteps)); V.GoapStatus = Result.Status; V.TotalCost = Result.TotalCost;
		switch (Result.Status)
		{
		case GOAP::EGoapStatus::Found:
			if (Result.StepCount > Config.MaxPlanSteps) { V.Disposition = EPlanningDisposition::BudgetExceeded; break; }
			V.Disposition = EPlanningDisposition::Found; V.StepCount = static_cast<std::uint32_t>(Result.StepCount);
			for (std::size_t P = 0; P < Result.StepCount; ++P) { V.Steps[P].Action = GoapSteps[P]; } break;
		case GOAP::EGoapStatus::AlreadySatisfied: V.Disposition = EPlanningDisposition::AlreadySatisfied; break;
		case GOAP::EGoapStatus::NoPlanWithinLimits: V.Disposition = EPlanningDisposition::NoPlan; break;
		case GOAP::EGoapStatus::NodeBudgetExceeded:
		case GOAP::EGoapStatus::WorkspaceTooSmall:
		case GOAP::EGoapStatus::OutputTooSmall: V.Disposition = EPlanningDisposition::BudgetExceeded; break;
		default: V.Disposition = EPlanningDisposition::InvalidGoal; break;
		}
	}
	else
	{
		HTN::FHtnRequest Request; Request.Root = G.HtnRoot; Request.InitialFacts = V.Facts.TrueBits; Request.Limits = {Config.HtnMaxOperations, Config.HtnMaxDepth};
		const auto Result = HTN::FHtnPlanner::Plan(G.Program->Data->Htn, Request, Htn, {std::span{HtnSteps}.first(Config.MaxPlanSteps), std::span{Trace.data(), Trace.size()}}); V.HtnStatus = Result.Status;
		switch (Result.Status)
		{
		case HTN::EHtnStatus::Found:
			if (Result.StepCount > Config.MaxPlanSteps) { V.Disposition = EPlanningDisposition::BudgetExceeded; break; }
			V.Disposition = EPlanningDisposition::Found; V.StepCount = static_cast<std::uint32_t>(Result.StepCount);
			for (std::size_t P = 0; P < Result.StepCount; ++P) { V.Steps[P] = {HtnSteps[P].OperatorId, HtnSteps[P].Primitive, HtnSteps[P].PayloadId}; } break;
		case HTN::EHtnStatus::NoPlan: V.Disposition = EPlanningDisposition::NoPlan; break;
		case HTN::EHtnStatus::BudgetExceeded:
		case HTN::EHtnStatus::WorkspaceTooSmall:
		case HTN::EHtnStatus::OutputTooSmall: V.Disposition = EPlanningDisposition::BudgetExceeded; break;
		default: V.Disposition = EPlanningDisposition::InvalidGoal; break;
		}
	}
	if (V.Disposition == EPlanningDisposition::Found || V.Disposition == EPlanningDisposition::AlreadySatisfied) { ++Counters.Found; }
	else if (V.Disposition == EPlanningDisposition::NoPlan) { ++Counters.NoPlan; }
	else if (V.Disposition == EPlanningDisposition::BudgetExceeded) { ++Counters.BudgetExceeded; }
	G.Current = V; Finish(Job, V);
}
ERuntimeStatus FRuntimePlanningData::Reply(FStageContext& C, FRuntimeRequestKey Request, const FRuntimePlanningReply& R) noexcept
{
	std::size_t Written = 0; const auto Status = EncodePlanningReply(R, ReplyBytes, Written);
	return Status == ERuntimeStatus::Ready ? C.CompleteRequest(Request, PlanningReplySchema, std::span{ReplyBytes}.first(Written)) : Status;
}
ERuntimeStatus FRuntimePlanningData::Flush(FStageContext& Context) noexcept
{
	for (const auto& J : Jobs)
	{
		if (!J.bUsed || !J.bTerminal || !RuntimePlanningExecution::Present(Context.Requests(), J.Request)) { continue; }
		FRuntimePlanningReply R; R.Kind = ERuntimePlanningCommand::Plan; R.Tick = Tick; R.Subject = J.Goal.Subject; R.Goal = J.Goal; R.Value = J.Terminal; R.Disposition = J.Terminal.Disposition;
		const auto Status = Reply(Context, J.Request, R); if (Status != ERuntimeStatus::Ready) { return Status; }
	}
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimePlanningState::Execute(FStageContext& Context) noexcept
{
	if (!Data || Data->bClosed) { return ERuntimeStatus::Ready; } auto& D = *Data; D.Tick = Context.Tick(); D.Attempts = 0; for (auto& S : D.Sources) { S.Attempts = 0; }
	for (auto& J : D.Jobs)
	{
		if (!J.bUsed || RuntimePlanningExecution::Present(Context.Requests(), J.Request)) { continue; }
		if (!J.bTerminal) { const auto G = D.FindGoal(J.Goal); if (G != NoPlanningIndex && D.Goals[G].Current.Key == J.Plan) { D.Invalidate(G, EPlanningInvalidation::Cancelled, false); } } J = {};
	}
	D.Validate(Context);
	for (const auto& Request : Context.Requests())
	{
		bool Existing = false; for (const auto& J : D.Jobs) { Existing |= J.bUsed && J.Request == Request.Key; } if (Existing) { continue; }
		if (Request.ReplyCapacity < PlanningReplyBytes)
		{
			const auto Status = Context.CompleteRequest(Request.Key, PlanningReplySchema, {}, {}, AITransport::ERequestOutcome::HandlerFailed); if (Status != ERuntimeStatus::Ready) { return Status; } continue;
		}
		FRuntimePlanningCommand C; FRuntimePlanningReply R; R.Tick = D.Tick; bool Pending = false;
		if (Request.Schema != PlanningCommandSchema || Request.bHasSnapshot || DecodePlanningCommand(Request.Payload, C) != ERuntimeStatus::Ready) { R.Disposition = EPlanningDisposition::InvalidValue; }
		else { R = D.Command(Context, {Request.Key.Source, Request.Key.Generation, Request.Key.Connection}, Request.Key, C, Pending); }
		if (!Pending) { const auto Status = D.Reply(Context, Request.Key, R); if (Status != ERuntimeStatus::Ready) { return Status; } }
	}
	const auto First = D.NextSource;
	for (std::uint32_t N = 0; N < D.Sources.size(); ++N)
	{
		const auto S = (First + N) % static_cast<std::uint32_t>(D.Sources.size()); if (!D.Sources[S].bUsed) { continue; } const auto Begin = D.Sources[S].NextGoal;
		for (std::uint32_t P = 0; P < D.Goals.size(); ++P)
		{
			const auto G = (Begin + P) % static_cast<std::uint32_t>(D.Goals.size());
			if (D.Goals[G].bUsed && D.Goals[G].Pending != NoPlanningIndex && D.Goals[G].Key.Subject.Source == D.Sources[S].Key) { D.Search(Context, G); }
		}
	}
	const auto Flushed = D.Flush(Context); if (Flushed != ERuntimeStatus::Ready) { return Flushed; }
	std::size_t Count = 0; for (const auto& G : D.Goals) { if (G.bUsed) { D.OutputPlans[Count++] = G.Current; } }
	std::size_t Written = 0; const auto Status = EncodePlanningFrame({D.Tick, D.Counters, std::span{D.OutputPlans.data(), D.OutputPlans.size()}.first(Count)}, std::span{D.Output.data(), D.Output.size()}, Written);
	return Status == ERuntimeStatus::Ready ? Context.Publish(std::span{D.Output.data(), D.Output.size()}.first(Written)) : Status;
}
}
