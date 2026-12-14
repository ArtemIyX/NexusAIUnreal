#include "RuntimeActionsData.h"
#include <algorithm>
namespace Nexus::AIRuntime
{
bool FRuntimeActionsData::CanAddSources(FAgentSourceKey A, FAgentSourceKey B) const noexcept
{
	if (bStopping) { return false; }
	if (B == A) { B = {}; }
	std::uint32_t Needed = 0, Available = 0;
	for (const auto& Key : {A, B})
	{
		if (Key == FAgentSourceKey{}) { continue; }
		bool Found = false;
		for (const auto& S : Sources) { if (S.bUsed && S.Key == Key) { if (S.bClosed) { return false; } Found = true; break; } }
		Needed += !Found;
	}
	for (const auto& S : Sources)
	{
		if (!S.bUsed) { ++Available; continue; }
		if (!S.bClosed || bStopping) { continue; }
		bool Referenced = false;
		for (const auto& M : Machines) { Referenced |= M.bUsed && (M.Peer == S.Key || M.Observation.Key.Subject.Source == S.Key); }
		for (const auto& V : Invocations) { Referenced |= V.bUsed && V.Peer == S.Key; }
		Available += !Referenced;
	}
	return Needed <= Available;
}
std::uint32_t FRuntimeActionsData::LeaseIndex(FRuntimeReservationLeaseKey Key) const noexcept
{
	for (std::uint32_t I = 0; I < Leases.size(); ++I) { if (Leases[I].Key.Ordinal && Leases[I].Key == Key) { return I; } }
	return NoActionIndex;
}
void FRuntimeActionsData::SyncReservations() noexcept
{
	if (!Config.bReservationsEnabled) { return; }
	std::size_t Count = 0; static_cast<void>(Table.GetSnapshot(std::span{Snapshots.data(), Snapshots.size()}, Count));
	for (auto& Row : Leases)
	{
		if (!Row.Key.Ordinal) { continue; }
		bool Found = false;
		for (std::size_t I = 0; I < Count; ++I)
		{
			const auto& S = Snapshots[I]; Found |= S.State == Reservations::EReservationSlotState::Occupied && S.ResourceIndex == Row.Handle.ResourceIndex && S.SlotIndex == Row.Handle.SlotIndex && S.Generation == Row.Handle.Generation;
		}
		if (!Found) { Row = {}; }
	}
}
void FRuntimeActionsData::RemoveSubject(FAgentLogicalKey Subject) noexcept
{
	for (std::uint32_t I = 0; I < Machines.size(); ++I) { if (Machines[I].bUsed && Machines[I].Observation.Key.Subject == Subject) { Stop(I, bStopping ? ERuntimeActionCancelReason::Shutdown : ERuntimeActionCancelReason::AgentRemoved, true); } }
	for (auto& Row : Leases)
	{
		if (Row.Key.Ordinal && Row.Key.Subject == Subject) { static_cast<void>(Table.Release({Row.Handle, {Subject.Incarnation, 1}, {}})); Row = {}; }
	}
}
void FRuntimeActionsData::Gather() noexcept
{
	MachineCount = 0; ReservationCount = 0;
	for (const auto& M : Machines) { if (M.bUsed) { OutputMachines[MachineCount++] = M.Observation; } }
	if (!Config.bReservationsEnabled) { return; }
	SyncReservations(); std::size_t Count = 0; static_cast<void>(Table.GetSnapshot(std::span{Snapshots.data(), Snapshots.size()}, Count));
	for (std::size_t I = 0; I < Count; ++I)
	{
		const auto& S = Snapshots[I]; auto& R = OutputReservations[ReservationCount++]; R = {}; R.Resource = S.Key; R.Slot = S.SlotIndex; R.State = S.State; R.ExpiryTick = S.ExpiryTick; R.Priority = S.Priority;
		for (const auto& Row : Leases) { if (Row.Key.Ordinal && Row.Handle.ResourceIndex == S.ResourceIndex && Row.Handle.SlotIndex == S.SlotIndex && Row.Handle.Generation == S.Generation) { R.Lease = Row.Key; break; } }
	}
}
FRuntimeActionReply FRuntimeActionsData::Command(FStageContext& Context, FAgentSourceKey Requester, const FRuntimeActionCommand& C) noexcept
{
	FRuntimeActionReply R; R.Kind = C.Kind; R.Tick = Tick; R.Disposition = EActionDisposition::Ready;
	auto Subject = C.Subject; if (Subject == FAgentLogicalKey{}) { Subject = C.Machine.Subject; } if (Subject == FAgentLogicalKey{}) { Subject = C.Lease.Subject; }
	if (C.Kind == ERuntimeActionCommand::RegisterSubject && Subject.Source == FAgentSourceKey{}) { Subject.Source = Requester; } R.Subject = Subject;
	if (C.Kind == ERuntimeActionCommand::ReadCounters) { R.Counters = Counters; return R; }
	if (C.Kind == ERuntimeActionCommand::ReadIntentionsAfter) { R.Disposition = ReadIntentions(Requester, C.Cursor, C.Limit, R); return R; }
	if (C.Kind == ERuntimeActionCommand::ReleaseIntentionsThrough) { R.Disposition = ReleaseIntentions(Requester, C.Cursor); return R; }
	if (C.Kind == ERuntimeActionCommand::ReadReservations)
	{
		if (!Config.bReservationsEnabled) { R.Disposition = EActionDisposition::Unsupported; return R; }
		if (!C.Limit || C.Limit > ActionsMaxResourceRead) { R.Disposition = EActionDisposition::InvalidValue; return R; }
		Gather(); std::size_t Count = 0;
		for (std::uint32_t I = 0; I < ReservationCount; ++I)
		{
			if (OutputReservations[I].Resource != C.Resource) { continue; }
			if (Count == C.Limit) { R.Disposition = EActionDisposition::Capacity; return R; }
			ReplyReservations[Count++] = OutputReservations[I];
		}
		if (!Count) { R.Disposition = EActionDisposition::InvalidValue; } R.Reservations = std::span{ReplyReservations}.first(Count); return R;
	}
	if (C.Kind == ERuntimeActionCommand::CompleteAction)
	{
		R.Disposition = EActionDisposition::StaleInvocation;
		for (auto& V : Invocations)
		{
			if (!V.bUsed || V.Key != C.Invocation) { continue; }
			if (V.Peer != Requester) { R.Disposition = EActionDisposition::Forbidden; return R; }
			if (!V.bActive || V.bResultReady) { return R; }
			const auto M = Find(V.Key.Machine); if (M == NoActionIndex) { return R; }
			V.bResultReady = true; V.bSucceeded = C.Result == ERuntimeActionResult::Success; Machines[M].bCompletionWake = true; ++Counters.Completions; R.Disposition = EActionDisposition::Ready; return R;
		}
		return R;
	}
	if (Subject.Source != Requester) { R.Disposition = EActionDisposition::Forbidden; return R; }
	if (C.Kind == ERuntimeActionCommand::RegisterSubject)
	{
		std::uint32_t Slot = 0; FAgentLogicalKey Key;
		const auto Status = Owner->PreflightSubject(Context, {Requester, Subject.Id}, Key, Slot);
		if (Status != ERuntimeStatus::Ready) { if (Status == ERuntimeStatus::DuplicateAgent) { R.Subject = Key; } R.Disposition = Status == ERuntimeStatus::DuplicateAgent ? EActionDisposition::DuplicateSubject : Status == ERuntimeStatus::GenerationExhausted ? EActionDisposition::IdentityExhausted : EActionDisposition::Capacity; return R; }
		const auto S = Source(Requester, true); if (S == NoActionIndex) { R.Disposition = EActionDisposition::Capacity; return R; }
		Owner->CommitSubject(Context, Slot, {Requester, Subject.Id}, R.Subject); bPristine = false; return R;
	}
	if (Owner->ValidateSubject(Context, Subject) != ERuntimeStatus::Ready) { R.Disposition = EActionDisposition::StaleSubject; return R; }
	if (C.Kind == ERuntimeActionCommand::RemoveSubject) { static_cast<void>(Owner->RemoveSubject(Context, Subject)); bPristine = false; return R; }
	if (C.Kind == ERuntimeActionCommand::Claim || C.Kind == ERuntimeActionCommand::Renew || C.Kind == ERuntimeActionCommand::Release)
	{
		if (!Config.bReservationsEnabled) { R.Disposition = EActionDisposition::Unsupported; return R; }
		if (C.Kind == ERuntimeActionCommand::Claim)
		{
			for (const auto& Row : Leases) { if (Row.Key.Ordinal && Row.Key.Subject == Subject && Row.Key.Resource == C.Resource) { R.Lease = Row.Key; R.Disposition = EActionDisposition::AlreadyOwned; R.ReservationStatus = Reservations::EReservationStatus::AlreadyOwned; return R; } }
			if (!C.LeaseTicks || C.LeaseTicks > ActionsMaxLeaseTicks || C.LeaseTicks > UINT64_MAX - Tick) { R.Disposition = EActionDisposition::InvalidValue; return R; }
			if (Seeds.NextLease == UINT64_MAX) { R.Disposition = EActionDisposition::IdentityExhausted; return R; }
			std::uint32_t Free = 0; while (Free < Leases.size() && Leases[Free].Key.Ordinal) { ++Free; }
			if (Free == Leases.size()) { R.Disposition = EActionDisposition::Capacity; R.ReservationStatus = Reservations::EReservationStatus::Full; return R; }
			if (!CanAddSources(Requester)) { R.Disposition = EActionDisposition::Capacity; return R; }
			Reservations::FReservationHandle Handle; R.ReservationStatus = Table.TryClaim({C.Resource, {Subject.Incarnation, 1}, C.LeaseTicks, C.Priority, {}}, Handle);
			if (R.ReservationStatus == Reservations::EReservationStatus::Acquired)
			{
				const auto CommittedSource = Source(Requester, true);
				NEXUS_CHECKF(CommittedSource != NoActionIndex, "Preflight reservation source capacity changed");
				R.Lease = {Subject, C.Resource, Seeds.NextLease++}; Leases[Free] = {R.Lease, Handle}; bPristine = false; return R;
			}
			R.Disposition = R.ReservationStatus == Reservations::EReservationStatus::Full ? EActionDisposition::Capacity : EActionDisposition::InvalidValue; return R;
		}
		if (C.Lease.Subject != Subject) { R.Disposition = EActionDisposition::Forbidden; return R; }
		const auto I = LeaseIndex(C.Lease); if (I == NoActionIndex) { R.Disposition = EActionDisposition::StaleLease; return R; }
		R.Lease = C.Lease;
		if (C.Kind == ERuntimeActionCommand::Renew) { R.ReservationStatus = Table.Renew({Leases[I].Handle, {Subject.Incarnation, 1}, C.LeaseTicks, {}}); }
		else { R.ReservationStatus = Table.Release({Leases[I].Handle, {Subject.Incarnation, 1}, {}}); }
		if (R.ReservationStatus != Reservations::EReservationStatus::Success) { R.Disposition = EActionDisposition::StaleLease; }
		else { if (C.Kind == ERuntimeActionCommand::Release) { Leases[I] = {}; } bPristine = false; } return R;
	}
	if (!Config.bHfsmEnabled) { R.Disposition = EActionDisposition::Unsupported; return R; }
	const auto Existing = Find(C.Machine);
	if (C.Kind == ERuntimeActionCommand::BindMachine || C.Kind == ERuntimeActionCommand::ReplaceMachine)
	{
		FRuntimeHfsmProgramLease Program;
		if (Programs->Find(C.Program, VisiblePrefix, Program) != EHfsmProgramPublicationStatus::Ready) { R.Disposition = EActionDisposition::UnknownProgram; return R; }
		if (Program->GetStats().Bindings > Config.MaxBindingsPerMachine) { R.Disposition = EActionDisposition::Capacity; return R; }
		if (C.Kind == ERuntimeActionCommand::ReplaceMachine && (Existing == NoActionIndex || Machines[Existing].Observation.Key.Subject != Subject)) { R.Disposition = EActionDisposition::StaleMachine; return R; }
		if (C.Machine.Subject != FAgentLogicalKey{} && C.Machine.Subject != Subject) { R.Disposition = EActionDisposition::InvalidValue; return R; }
		std::uint32_t Slot = Existing, Used = 0;
		for (std::uint32_t I = 0; I < Machines.size(); ++I) { Used += Machines[I].bUsed && Machines[I].Observation.Key.Subject.Source == Requester; if (Slot == NoActionIndex && !Machines[I].bUsed) { Slot = I; } }
		if (C.Kind == ERuntimeActionCommand::BindMachine)
		{
			for (const auto& M : Machines) { if (M.bUsed && M.Observation.Key.Subject == Subject) { R.Disposition = EActionDisposition::DuplicateMachine; return R; } }
			if (Used >= Config.MaxMachinesPerSource) { R.Disposition = EActionDisposition::Capacity; return R; }
		}
		if (Slot == NoActionIndex) { R.Disposition = EActionDisposition::Capacity; return R; }
		if (Seeds.NextMachine == UINT64_MAX) { R.Disposition = EActionDisposition::IdentityExhausted; return R; }
		const auto Peer = C.ActionPeer == FAgentSourceKey{} ? Requester : C.ActionPeer;
		if (!Owner->IsSourceConnected(Context, Peer)) { R.Disposition = EActionDisposition::Closed; return R; }
		ConditionVM::FConditionBundleLease BoundConditions;
		if (Program->GetStats().Guards)
		{
			if (Owner->ResolveConditions(Context, Program->Data->ConditionKey, BoundConditions) != EActionDisposition::Ready || !std::equal(Program->Data->ConditionBytes().begin(), Program->Data->ConditionBytes().end(), BoundConditions->GetCanonicalBytes().begin(), BoundConditions->GetCanonicalBytes().end())) { R.Disposition = EActionDisposition::InvalidBinding; return R; }
			std::uint64_t Epoch = C.ExpectedEpoch;
			for (const auto& G : Program->Data->Guards)
			{
				std::uint64_t Current = 0; const auto S = Owner->ValidateGuard(Context, Requester, C.AgentBoard, C.SquadBoard, BoundConditions, G.Program, Epoch, Current);
				if (S != EBlackboardDisposition::Ready) { R.Disposition = S == EBlackboardDisposition::StaleRevision ? EActionDisposition::StaleRevision : EActionDisposition::InvalidBinding; return R; } if (G.bUsesBoards) { Epoch = Current; }
			}
		}
		if (!CanAddSources(Peer, Requester)) { R.Disposition = EActionDisposition::Capacity; return R; }
		static_cast<void>(Source(Peer, true)); static_cast<void>(Source(Requester, true));
		if (Existing != NoActionIndex) { Stop(Existing, ERuntimeActionCancelReason::Stopped, true); }
		auto& M = Machines[Slot]; M.bUsed = true; M.Program = std::move(Program); M.Conditions = std::move(BoundConditions);
		M.Observation = {}; M.Observation.Key = {Subject, Seeds.NextMachine, Seeds.NextMachine}; ++Seeds.NextMachine;
		M.Observation.Program = C.Program; M.Agent = C.AgentBoard; M.Squad = C.SquadBoard; M.Peer = Peer; M.Events = 0; M.LastAttemptTick = 0; M.ConditionEvents = 0; M.bCompletionWake = false;
		R.Machine = M.Observation; bPristine = false; return R;
	}
	if (Existing == NoActionIndex || Machines[Existing].Observation.Key.Subject != Subject) { R.Disposition = EActionDisposition::StaleMachine; return R; }
	auto& M = Machines[Existing];
	switch (C.Kind)
	{
	case ERuntimeActionCommand::ReadMachine: break;
	case ERuntimeActionCommand::StartMachine:
		if (M.Observation.bRunning) { R.Disposition = EActionDisposition::DuplicateMachine; } else { Advance(Existing, Context, true); R.Disposition = M.Observation.Disposition; } break;
	case ERuntimeActionCommand::StopMachine: Stop(Existing, ERuntimeActionCancelReason::Stopped, false); break;
	case ERuntimeActionCommand::RemoveMachine: Stop(Existing, ERuntimeActionCancelReason::Stopped, true); bPristine = false; return R;
	case ERuntimeActionCommand::SignalEvents:
		if (C.Events & ActionCompletionEvent) { R.Disposition = EActionDisposition::InvalidValue; } else { M.Events |= C.Events; M.ConditionEvents |= C.ConditionEvents; bPristine = false; } break;
	default: R.Disposition = EActionDisposition::Unsupported; break;
	}
	R.Machine = M.Observation; return R;
}
}
