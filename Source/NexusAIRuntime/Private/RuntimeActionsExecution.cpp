#include "RuntimeActionsData.h"
#include "AIRuntime/RuntimeActionsProtocol.h"
#include <algorithm>
namespace Nexus::AIRuntime
{
void FRuntimeActionsData::PrepareCallback(std::uint32_t Index) noexcept
{
	auto& M = Machines[Index]; const auto& P = *M.Program->Data;
	M.Callback = {std::span{P.Tasks.data(), P.Tasks.size()}, std::span{P.Bindings.data(), P.Bindings.size()},
		std::span{CallbackBindings.data(), CallbackBindings.size()}.first(P.Bindings.size()),
		std::span{CachedGuards.data(), CachedGuards.size()}.first(P.Guards.size()), std::span{Operations.data(), Operations.size()}, 0, 0};
	const auto Map = Bindings(Index);
	for (std::size_t B = 0; B < M.Callback.BindingState.size(); ++B)
	{
		auto& C = M.Callback.BindingState[B]; C = {}; C.Invocation = Map[B];
		if (Map[B] != NoActionIndex)
		{
			const auto& V = Invocations[Map[B]]; C.bActive = V.bActive; C.bResultReady = V.bResultReady; C.bSucceeded = V.bSucceeded;
		}
	}
}
void FRuntimeActionsData::CommitCallback(std::uint32_t Index) noexcept
{
	auto& M = Machines[Index]; auto Map = Bindings(Index); const auto& P = *M.Program->Data;
	for (const auto& C : M.Callback.BindingState)
	{
		if (C.bConsumed && C.Invocation != NoActionIndex) { EndInvocation(C.Invocation, CancelReason); }
	}
	for (std::uint32_t O = 0; O < M.Callback.OperationCount; ++O)
	{
		const auto& Op = M.Callback.Operations[O];
		if (Op.Kind == ERuntimeDeferredAction::End) { EndInvocation(Op.Invocation, CancelReason); if (Map[Op.Binding] == Op.Invocation) { Map[Op.Binding] = NoActionIndex; } continue; }
		std::uint32_t VIndex = 0; while (VIndex < Invocations.size() && Invocations[VIndex].bUsed) { ++VIndex; }
		const auto S = Source(M.Peer, false); const auto First = std::size_t(S) * Config.BeginJournalPerPeer;
		std::size_t Row = First; while (Row < First + Config.BeginJournalPerPeer && Begins[Row].bUsed) { ++Row; }
		NEXUS_CHECKF(VIndex < Invocations.size() && Row < First + Config.BeginJournalPerPeer, "Preflight action reservation violated");
		auto& V = Invocations[VIndex]; V = {}; V.bUsed = V.bActive = true; V.Peer = M.Peer;
		V.Key = {M.Observation.Key, M.Program->GetKey(), Op.Binding, Seeds.NextInvocation++}; V.BeginSequence = Seeds.NextEvent++;
		const auto& Task = P.Tasks[P.Bindings[Op.Binding]];
		auto& R = Begins[Row]; R.bUsed = true; R.Value = {}; R.Value.Sequence = V.BeginSequence; R.Value.Tick = Tick;
		R.Value.Destination = M.Peer; R.Value.Invocation = V.Key; R.Value.Action = Task.Action; R.Value.ParameterCount = Task.ParameterCount; R.Value.Parameters = Task.Parameters;
		Sources[S].Highest = V.BeginSequence; Map[Op.Binding] = VIndex; ++ReservedCancels; ++Counters.Begins;
	}
}
void FRuntimeActionsData::Stop(std::uint32_t Index, ERuntimeActionCancelReason Reason, bool Remove) noexcept
{
	auto& M = Machines[Index]; if (!M.bUsed) { return; }
	if (M.Observation.bRunning)
	{
		PrepareCallback(Index); CancelReason = Reason;
		static_cast<void>(HFSM::FHfsmRuntime::Stop(M.Kernel)); CommitCallback(Index);
		M.Observation.bRunning = false; M.Observation.Status = HFSM::EHfsmStatus::Idle; M.Observation.LastTick = Tick; ++Counters.Stops;
	}
	for (auto V : Bindings(Index)) { if (V != NoActionIndex) { EndInvocation(V, Reason); } }
	M.Events = 0; M.ConditionEvents = 0; M.bCompletionWake = false;
	if (Remove)
	{
		M.bUsed = false; M.Program.reset(); M.Conditions.reset(); M.Observation = {}; M.Callback = {};
		std::fill(Bindings(Index).begin(), Bindings(Index).end(), NoActionIndex);
	}
}
EActionDisposition FRuntimeActionsData::Preflight(std::uint32_t Index, FStageContext& Context, bool Start) noexcept
{
	auto& M = Machines[Index]; const auto& P = *M.Program->Data;
	if (!Owner->IsSourceConnected(Context, M.Peer)) { return EActionDisposition::Closed; }
	if (P.Stats.GuardInstructions > Config.GuardInstructionsPerTick) { return EActionDisposition::BudgetTooSmall; }
	const auto SourceIndex = Source(M.Observation.Key.Subject.Source, false);
	if (M.LastAttemptTick == Tick || SourceIndex == NoActionIndex || Steps >= Config.MachineStepsPerTick || Sources[SourceIndex].Steps >= Config.MachineStepsPerSource ||
		P.Stats.GuardInstructions > Config.GuardInstructionsPerTick - Instructions) { return EActionDisposition::BudgetDeferred; }
	if ((Start ? Counters.Starts : Counters.Steps) == UINT64_MAX || (P.Guards.size() && Counters.GuardErrors == UINT64_MAX)) { return EActionDisposition::IdentityExhausted; }
	std::uint64_t Epoch = 0;
	for (const auto& Guard : P.Guards)
	{
		std::uint64_t Current = 0;
		if (Owner->ValidateGuard(Context, M.Observation.Key.Subject.Source, M.Agent, M.Squad, M.Conditions, Guard.Program, Epoch, Current) != EBlackboardDisposition::Ready) { return EActionDisposition::InvalidBinding; }
		if (Guard.bUsesBoards) { Epoch = Current; }
	}
	// Charge actual candidate work even when its copied intentions later encounter backpressure.
	M.LastAttemptTick = Tick; ++Steps; ++Sources[SourceIndex].Steps; Instructions += P.Stats.GuardInstructions;
	if (Sources[SourceIndex].Steps == 1) { Sources[SourceIndex].NextMachine = (Index + 1) % static_cast<std::uint32_t>(Machines.size()); }
	if (Steps == 1) { NextSource = (SourceIndex + 1) % static_cast<std::uint32_t>(Sources.size()); }
	M.Observation.GuardEpoch = Epoch;
	std::uint32_t Referenced = 0;
	constexpr std::size_t CanonicalTransitionGuardOffset = 20;
	const auto TransitionOffset = RuntimeHfsmCanonical::HeaderBytes + std::size_t(P.Stats.States) * RuntimeHfsmCanonical::StateBytes +
		std::size_t(P.Stats.Bindings) * RuntimeHfsmCanonical::BindingBytes + std::size_t(P.Stats.Tasks) * RuntimeHfsmCanonical::TaskBytes;
	for (std::uint32_t T = 0; T < P.Stats.Transitions; ++T)
	{
		const auto Offset = TransitionOffset + std::size_t(T) * RuntimeHfsmCanonical::TransitionBytes + CanonicalTransitionGuardOffset;
		std::uint32_t Guard = 0;
		for (std::uint32_t Byte = 0; Byte < 4; ++Byte) { Guard |= std::uint32_t(std::to_integer<std::uint8_t>(P.Canonical[Offset + Byte])) << (8 * Byte); }
		if (Guard != HFSM::FHfsmLimits::InvalidId) { Referenced |= std::uint32_t{1} << Guard; }
	}
	for (std::uint32_t G = 0; G < P.Guards.size(); ++G)
	{
		CachedGuards[G] = {};
		if (!(Referenced & (std::uint32_t{1} << G))) { continue; }
		FRuntimeBlackboardEvaluation E;
		const auto Status = Owner->EvaluateGuard(Context, M.Observation.Key.Subject.Source, M.Agent, M.Squad, M.Conditions, P.Guards[G].Program, Start ? 0 : M.ConditionEvents, Epoch, E);
		if (Status != EBlackboardDisposition::Ready && Status != EBlackboardDisposition::EvaluationFailed) { return EActionDisposition::InvalidBinding; }
		CachedGuards[G] = {Status == EBlackboardDisposition::Ready && E.ResultBits != 0, E.Diagnostic};
	}
	return EActionDisposition::Ready;
}
EActionDisposition FRuntimeActionsData::PreflightOperations(std::uint32_t Index) const noexcept
{
	const auto& M = Machines[Index]; std::uint64_t NewBegins = 0, Ends = 0, CancelEvents = 0;
	for (std::uint32_t O = 0; O < M.Callback.OperationCount; ++O) { NewBegins += M.Callback.Operations[O].Kind == ERuntimeDeferredAction::Begin; }
	std::size_t Free = 0, Retiring = 0, PeerUsed = 0, OwnerUsed = 0, FreeBegins = 0;
	for (std::uint32_t I = 0; I < Invocations.size(); ++I)
	{
		const auto& V = Invocations[I]; Free += !V.bUsed; PeerUsed += V.bUsed && V.Peer == M.Peer;
		OwnerUsed += V.bUsed && V.Key.Machine.Subject.Source == M.Observation.Key.Subject.Source;
		if (!V.bUsed || !V.bActive || V.Key.Machine != M.Observation.Key) { continue; }
		bool WillEnd = false;
		for (const auto& B : M.Callback.BindingState) { WillEnd |= B.Invocation == I && B.bConsumed; }
		for (std::uint32_t O = 0; O < M.Callback.OperationCount; ++O) { WillEnd |= M.Callback.Operations[O].Kind == ERuntimeDeferredAction::End && M.Callback.Operations[O].Invocation == I; }
		if (!WillEnd) { continue; }
		++Ends; CancelEvents += !V.bResultReady; Retiring += V.bResultReady && !V.BeginSequence && !V.bCancelPending;
	}
	std::uint32_t PeerIndex = NoActionIndex;
	for (std::uint32_t S = 0; S < Sources.size(); ++S) { if (Sources[S].bUsed && Sources[S].Key == M.Peer) { PeerIndex = S; break; } }
	if (PeerIndex == NoActionIndex) { return EActionDisposition::Capacity; }
	for (std::size_t R = std::size_t(PeerIndex) * Config.BeginJournalPerPeer; R < std::size_t(PeerIndex + 1) * Config.BeginJournalPerPeer; ++R) { FreeBegins += !Begins[R].bUsed; }
	if (NewBegins > Free + Retiring || NewBegins > FreeBegins || NewBegins > Config.MaxInvocationsPerSource - (std::min)(std::size_t(Config.MaxInvocationsPerSource), PeerUsed - Retiring) ||
		NewBegins > Config.MaxInvocationsPerSource - (std::min)(std::size_t(Config.MaxInvocationsPerSource), OwnerUsed - Retiring)) { return EActionDisposition::BudgetDeferred; }
	if (Ends > ReservedCancels || NewBegins > UINT64_MAX - Seeds.NextInvocation || NewBegins > UINT64_MAX - Counters.Begins) { return EActionDisposition::IdentityExhausted; }
	const auto Events = NewBegins + CancelEvents, Reserved = ReservedCancels - Ends + NewBegins;
	if (Events > UINT64_MAX - Seeds.NextEvent || Reserved > UINT64_MAX - Seeds.NextEvent - Events ||
		CancelEvents > UINT64_MAX - Counters.Cancels || Reserved > UINT64_MAX - Counters.Cancels - CancelEvents) { return EActionDisposition::IdentityExhausted; }
	return EActionDisposition::Ready;
}
void FRuntimeActionsData::Advance(std::uint32_t Index, FStageContext& Context, bool Start) noexcept
{
	auto& M = Machines[Index]; const auto PreviousEpoch = M.Observation.GuardEpoch; const auto Status = Preflight(Index, Context, Start);
	M.Observation.Disposition = Status;
	if (Status != EActionDisposition::Ready)
	{
		if (Status == EActionDisposition::BudgetDeferred) { ++Counters.Deferred; }
		else { Stop(Index, Status == EActionDisposition::Closed ? ERuntimeActionCancelReason::PeerClosed : ERuntimeActionCancelReason::InvalidBinding, false); }
		return;
	}
	PrepareCallback(Index); CancelReason = ERuntimeActionCancelReason::Transition;
	const auto Copied = CandidateKernel.CopyStateFrom(M.Kernel, &M.Callback);
	NEXUS_CHECKF(Copied == HFSM::EHfsmStatus::Ready, "Prepared HFSM candidate capacity mismatch");
	if (Copied != HFSM::EHfsmStatus::Ready) { M.Observation.Disposition = EActionDisposition::Capacity; return; }
	const auto R = Start ? HFSM::FHfsmRuntime::Start(M.Program->Data->Kernel, CandidateKernel, &M.Callback) : HFSM::FHfsmRuntime::Step(CandidateKernel, M.Events | (M.bCompletionWake ? ActionCompletionEvent : 0));
	auto OutputStatus = PreflightOperations(Index);
	if (OutputStatus == EActionDisposition::Ready)
	{
		const auto Committed = M.Kernel.CopyStateFrom(CandidateKernel, &M.Callback);
		NEXUS_CHECKF(Committed == HFSM::EHfsmStatus::Ready, "Prepared HFSM commit capacity mismatch");
		if (Committed != HFSM::EHfsmStatus::Ready) { OutputStatus = EActionDisposition::Capacity; }
	}
	HFSM::FHfsmInstance Empty;
	const auto Cleared = CandidateKernel.CopyStateFrom(Empty, nullptr);
	NEXUS_CHECKF(Cleared == HFSM::EHfsmStatus::Ready, "Prepared HFSM candidate reset failed");
	if (OutputStatus != EActionDisposition::Ready)
	{
		M.Observation.GuardEpoch = PreviousEpoch; M.Observation.Disposition = OutputStatus;
		if (OutputStatus == EActionDisposition::BudgetDeferred) { ++Counters.Deferred; }
		else { Stop(Index, ERuntimeActionCancelReason::InvalidBinding, false); }
		return;
	}
	CommitCallback(Index);
	if (!Start) { M.Events = 0; M.ConditionEvents = 0; M.bCompletionWake = false; }
	M.Observation.Status = R.Status; M.Observation.ActiveLeaf = R.ActiveLeaf; M.Observation.Transition = R.Transition;
	M.Observation.bRunning = R.Status == HFSM::EHfsmStatus::Running || R.Status == HFSM::EHfsmStatus::Waiting;
	M.Observation.LastTick = Tick; M.Observation.GuardDiagnostic = {};
	for (std::uint32_t G = 0; G < M.Program->Data->Guards.size(); ++G)
	{
		if ((M.Callback.GuardsUsed & (std::uint32_t{1} << G)) && CachedGuards[G].Diagnostic.Error != ConditionVM::EConditionEvalError::None)
		{
			M.Observation.Disposition = EActionDisposition::EvaluationFailed; M.Observation.GuardDiagnostic = CachedGuards[G].Diagnostic; ++Counters.GuardErrors; break;
		}
	}
	if (Start) { ++Counters.Starts; } else { ++Counters.Steps; }
	bPristine = false;
}
ERuntimeStatus FRuntimeActionsData::Reply(FStageContext& C, FRuntimeRequestKey Key, const FRuntimeActionReply& R) noexcept
{
	std::size_t Written = 0; const auto Status = EncodeActionsReply(R, ReplyBytes, Written);
	return Status == ERuntimeStatus::Ready ? C.CompleteRequest(Key, ActionsReplySchema, std::span{ReplyBytes}.first(Written)) : Status;
}
ERuntimeStatus FRuntimeActionsState::Execute(FStageContext& Context) noexcept
{
	if (!Data || Data->bClosed) { return ERuntimeStatus::Ready; }
	auto& D = *Data; D.Tick = Context.Tick(); D.Steps = 0; D.Instructions = 0;
	for (auto& S : D.Sources) { S.Steps = 0; }
	for (std::uint32_t I = 0; I < D.Machines.size(); ++I)
	{
		if (D.Machines[I].bUsed && ValidateSubject(Context, D.Machines[I].Observation.Key.Subject) != ERuntimeStatus::Ready) { D.Stop(I, ERuntimeActionCancelReason::AgentRemoved, true); }
	}
	if (D.Config.bReservationsEnabled) { static_cast<void>(D.Table.BeginTick(D.Tick)); D.SyncReservations(); }
	for (const auto& Request : Context.Requests())
	{
		if (Request.ReplyCapacity < ActionsReplyBytes)
		{
			const auto S = Context.CompleteRequest(Request.Key, ActionsReplySchema, {}, {}, AITransport::ERequestOutcome::HandlerFailed); if (S != ERuntimeStatus::Ready) { return S; } continue;
		}
		FRuntimeActionCommand C; FRuntimeActionReply R; R.Tick = D.Tick;
		if (Request.Schema != ActionsCommandSchema || Request.bHasSnapshot || DecodeActionsCommand(Request.Payload, C) != ERuntimeStatus::Ready) { R.Disposition = EActionDisposition::InvalidValue; }
		else { R = D.Command(Context, {Request.Key.Source, Request.Key.Generation, Request.Key.Connection}, C); }
		const auto S = D.Reply(Context, Request.Key, R); if (S != ERuntimeStatus::Ready) { return S; }
	}
	const auto FirstSource = D.NextSource;
	for (std::uint32_t N = 0; N < D.Sources.size(); ++N)
	{
		const auto S = (FirstSource + N) % static_cast<std::uint32_t>(D.Sources.size()); auto& Source = D.Sources[S]; if (!Source.bUsed || Source.bClosed) { continue; }
		const auto Begin = Source.NextMachine;
		for (std::uint32_t J = 0; J < D.Machines.size(); ++J)
		{
			const auto I = (Begin + J) % static_cast<std::uint32_t>(D.Machines.size()); auto& M = D.Machines[I];
			if (!M.bUsed || !M.Observation.bRunning || M.Observation.Key.Subject.Source != Source.Key || M.LastAttemptTick == D.Tick) { continue; }
			const auto Parked = M.Kernel.GetParkedEventMask(); if (Parked && !(*Parked & (M.Events | (M.bCompletionWake ? ActionCompletionEvent : 0)))) { continue; }
			D.Advance(I, Context, false);
		}
	}
	D.Gather(); std::size_t Written = 0;
	const auto Status = EncodeActionsFrame({D.Tick, D.Counters, std::span{D.OutputMachines.data(), D.OutputMachines.size()}.first(D.MachineCount), std::span{D.OutputReservations.data(), D.OutputReservations.size()}.first(D.ReservationCount)}, std::span{D.Output.data(), D.Output.size()}, Written);
	return Status == ERuntimeStatus::Ready ? Context.Publish(std::span{D.Output.data(), D.Output.size()}.first(Written)) : Status;
}
}
