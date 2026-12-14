#include "UtilityClientState.h"

namespace Nexus::Utility
{
FUtilityClientResult FUtilityClientState::Enqueue(FUtilityClientToken Token, AIRuntime::FUtilityCommandView Command,
	const FUtilityRuntimeProfileLease& Profile, std::uint64_t Operation, std::uint64_t CaptureGeneration) noexcept
{
	if (bClosed) { return {EUtilityClientStatus::Closed}; }
	if (!Valid(Token) || Retiring(Token.Slot)) { return {EUtilityClientStatus::StaleToken}; }
	FUtilityClientCommand* Destination = nullptr;
	for (auto& Item : Outbox)
	{
		if (!Item.bUsed) { Destination = &Item; break; }
	}
	if (!Destination) { return {EUtilityClientStatus::Full}; }
	if (Operation == std::numeric_limits<std::uint64_t>::max()) { return {EUtilityClientStatus::IdentityExhausted}; }
	if (Command.Facts.size() > AIRuntime::UtilityProtocolMaxFacts || Command.Targets.size() > AIRuntime::UtilityProtocolMaxTargets)
	{
		return {EUtilityClientStatus::InvalidInput};
	}
	for (const auto& Target : Command.Targets)
	{
		if (Target.Facts.size() > AIRuntime::UtilityProtocolMaxFacts) { return {EUtilityClientStatus::InvalidInput}; }
	}
	Command.LogicalId = Token.Generation;
	Command.Incarnation = Agents[Token.Slot].Mirror.bRegistered ? Agents[Token.Slot].Mirror.Agent.Incarnation : 1;
	AIRuntime::FUtilityCatalogTransaction Transaction;
	FUtilityRuntimeProfileLease Canonical;
	if (Profile)
	{
		const auto Cached = CacheProfile(Profile, Transaction);
		if (Cached.Status != EUtilityClientStatus::Ready) { return Cached; }
		Canonical = Transaction.CanonicalProfile();
		Command.Revision = Transaction.Key();
		Command.ProfileBytes = Canonical->GetCooked().GetBytes();
	}
	AIRuntime::FUtilityCommandSizes Sizes;
	if (AIRuntime::EncodeUtilityCommand(Command, PayloadScratch, std::span{SnapshotScratch.data(), SnapshotScratch.size()}, Sizes)
		!= AIRuntime::ERuntimeStatus::Ready)
	{
		return {EUtilityClientStatus::InvalidInput};
	}
	if (Canonical)
	{
		AIRuntime::FUtilityRevisionKey Key;
		const auto Published = Publisher.TryPublish(Canonical, Key);
		if (Published != AIRuntime::EUtilityPublicationStatus::Ready) { return UtilityClientPublication(Published); }
		const auto Committed = Transaction.Commit();
		if (Committed != AIRuntime::EUtilityPublicationStatus::Ready) { return UtilityClientPublication(Committed); }
	}
	*Destination = {};
	Destination->Token = Token;
	Destination->Operation = Operation;
	Destination->Kind = Command.Kind;
	Destination->Profile = std::move(Canonical);
	Destination->Revision = Command.Revision;
	Destination->FactCount = static_cast<std::uint32_t>(Command.Facts.size());
	Destination->TargetCount = static_cast<std::uint32_t>(Command.Targets.size());
	Destination->TargetSequence = Command.TargetSequence;
	Destination->CaptureLocalGeneration = CaptureGeneration;
	Destination->bFar = Command.bFar;
	Destination->bWake = Command.bWake;
	std::copy(Command.Facts.begin(), Command.Facts.end(), Destination->Facts.begin());
	for (std::size_t Index = 0; Index < Command.Targets.size(); ++Index)
	{
		const auto& Target = Command.Targets[Index];
		std::copy(Target.Facts.begin(), Target.Facts.end(), Destination->TargetFacts[Index].begin());
		Destination->Targets[Index] = Target;
		Destination->Targets[Index].Facts = std::span{Destination->TargetFacts[Index]}.first(Target.Facts.size());
	}
	Destination->bUsed = true;
	return {EUtilityClientStatus::Queued, AIRuntime::ERuntimeStatus::Ready, AIRuntime::EUtilityPublicationStatus::Ready, Operation};
}

FUtilityClientResult FUtilityClientSession::Queue(FUtilityClientToken Token, AIRuntime::FUtilityCommandView Command,
	FUtilityRuntimeProfileLease Profile) noexcept
{
	if (CloseRequested.load(std::memory_order_acquire)) { return {EUtilityClientStatus::Closed}; }
	FUtilityClientGate Lock(Gate);
	if (!Lock) { return {EUtilityClientStatus::Busy}; }
	if (CloseRequested.load(std::memory_order_acquire)) { return {EUtilityClientStatus::Closed}; }
	if (!State) { return {EUtilityClientStatus::NotPrepared}; }
	const auto Result = State->Enqueue(Token, Command, Profile, NextOperation);
	if (Result.Status == EUtilityClientStatus::Queued) { ++NextOperation; }
	return Result;
}
FUtilityClientResult FUtilityClientSession::TrySelectProfile(FUtilityClientToken Token, FUtilityRuntimeProfileLease Profile) noexcept
{
	AIRuntime::FUtilityCommandView Command;
	Command.Kind = AIRuntime::EUtilityCommand::SelectRevision;
	return Queue(Token, Command, std::move(Profile));
}
FUtilityClientResult FUtilityClientSession::TrySetFacts(FUtilityClientToken Token, std::span<const FUtilityFactSample> Facts, bool bWake) noexcept
{
	AIRuntime::FUtilityCommandView Command;
	Command.Kind = AIRuntime::EUtilityCommand::SetFacts;
	Command.Facts = Facts;
	Command.bWake = bWake;
	return Queue(Token, Command);
}
FUtilityClientResult FUtilityClientSession::TrySetTargets(FUtilityClientToken Token, std::uint64_t Sequence,
	std::span<const FUtilityTargetSample> Targets) noexcept
{
	AIRuntime::FUtilityCommandView Command;
	Command.Kind = AIRuntime::EUtilityCommand::ReplaceTargets;
	Command.TargetSequence = Sequence;
	Command.Targets = Targets;
	return Queue(Token, Command);
}
FUtilityClientResult FUtilityClientSession::TryWake(FUtilityClientToken Token) noexcept
{
	AIRuntime::FUtilityCommandView Command;
	Command.Kind = AIRuntime::EUtilityCommand::Wake;
	return Queue(Token, Command);
}
FUtilityClientResult FUtilityClientSession::TryComplete(FUtilityClientToken Token) noexcept
{
	AIRuntime::FUtilityCommandView Command;
	Command.Kind = AIRuntime::EUtilityCommand::Complete;
	return Queue(Token, Command);
}
FUtilityClientResult FUtilityClientSession::TrySetFar(FUtilityClientToken Token, bool bFar) noexcept
{
	AIRuntime::FUtilityCommandView Command;
	Command.Kind = AIRuntime::EUtilityCommand::SetFar;
	Command.bFar = bFar;
	return Queue(Token, Command);
}

bool FUtilityClientState::Submit(std::uint32_t Slot, AIRuntime::FUtilityCommandView Command, std::uint64_t Operation,
	bool bAutomatic, std::uint64_t CaptureGeneration, FUtilityClientProgress& Progress) noexcept
{
	if (CloseRequested->load(std::memory_order_acquire)) { return false; }
	const bool bLifecycle = Command.Kind == AIRuntime::EUtilityCommand::Register || Command.Kind == AIRuntime::EUtilityCommand::Remove;
	if (!bLifecycle && PendingCount() >= Config.MaxPending - 2) { return false; }
	FUtilityClientPending* Reservation = nullptr;
	for (auto& Item : Pending)
	{
		if (!Item.bUsed) { Reservation = &Item; break; }
	}
	if (!Reservation || Sequence == std::numeric_limits<std::uint64_t>::max()) { return false; }
	auto& Agent = Agents[Slot];
	Command.LogicalId = Agent.Generation;
	Command.Incarnation = Command.Kind == AIRuntime::EUtilityCommand::Register ? 0 : Agent.Mirror.Agent.Incarnation;
	AIRuntime::FUtilityCommandSizes Sizes;
	if (AIRuntime::EncodeUtilityCommand(Command, PayloadScratch, std::span{SnapshotScratch.data(), SnapshotScratch.size()}, Sizes)
		!= AIRuntime::ERuntimeStatus::Ready) { return false; }
	AITransport::FSnapshotLease Snapshot;
	if (Sizes.SnapshotBytes != 0)
	{
		if (SnapshotRevision == std::numeric_limits<std::uint64_t>::max()) { return false; }
		const auto Schema = Command.Kind == AIRuntime::EUtilityCommand::ReplaceTargets
			? AIRuntime::EUtilityWireSchema::Targets : AIRuntime::EUtilityWireSchema::Profile;
		if (Ports.Snapshots.TryPublishSnapshot(static_cast<std::uint32_t>(Schema), SnapshotRevision + 1,
			std::span{SnapshotScratch.data(), Sizes.SnapshotBytes}) != AITransport::ETransportStatus::Success) { return false; }
		++SnapshotRevision;
		if (Ports.Snapshots.TryAcquirePublishedSnapshot(Snapshot) != AITransport::ETransportStatus::Success) { return false; }
	}
	if (CloseRequested->load(std::memory_order_acquire)) { return false; }
	Reservation->bUsed = true;
	AITransport::FRequestTicket Ticket;
	const auto Status = Ports.Requests.TryRequest({Sequence + 1, 0, AIRuntime::UtilityStageId,
		static_cast<std::uint32_t>(AIRuntime::EUtilityWireSchema::Command), std::span{PayloadScratch}.first(Sizes.PayloadBytes)},
		Snapshot.IsValid() ? &Snapshot : nullptr, Ticket);
	if (Status != AITransport::ETransportStatus::Success)
	{
		*Reservation = {};
		if (Status == AITransport::ETransportStatus::Closed) { bClosed = true; }
		return false;
	}
	Reservation->Ticket = Ticket;
	Reservation->Token = {Identity, Agent.Generation, Slot};
	Reservation->Kind = Command.Kind;
	Reservation->Sequence = ++Sequence;
	Reservation->Operation = Operation;
	Reservation->Incarnation = Command.Incarnation;
	Reservation->CaptureLocalGeneration = CaptureGeneration;
	Reservation->CaptureServerGeneration = Command.CaptureGeneration;
	Reservation->CaptureOffset = Command.CaptureOffset;
	Reservation->bAutomatic = bAutomatic;
	++Progress.Submitted;
	return true;
}

bool FUtilityClientState::SubmitLifecycle(FUtilityClientProgress& Progress) noexcept
{
	for (std::uint32_t Attempt = 0; Attempt < Agents.size(); ++Attempt)
	{
		const std::uint32_t Slot = AgentCursor++ % static_cast<std::uint32_t>(Agents.size());
		auto& Agent = Agents[Slot];
		if (!Agent.bUsed) { continue; }
		if (Retiring(Slot))
		{
			for (auto& Item : Outbox)
			{
				if (Item.bUsed && Item.Token.Slot == Slot && Item.Token.Generation == Agent.Generation) { Item = {}; }
			}
			if (!Agent.bRegisterSent || Agent.bRegisterFailed) { DropAgent(Slot); continue; }
			if (!Agent.Mirror.bRegistered || Agent.bRemoveSent) { continue; }
			AIRuntime::FUtilityCommandView Command;
			Command.Kind = AIRuntime::EUtilityCommand::Remove;
			if (Submit(Slot, Command, 0, true, 0, Progress)) { Agent.bRemoveSent = true; return true; }
			return false;
		}
		if (!Agent.bRegisterSent)
		{
			AIRuntime::FUtilityCommandView Command;
			Command.Kind = AIRuntime::EUtilityCommand::Register;
			Command.Revision = Agent.Revision;
			Command.ProfileBytes = Agent.Profile->GetCooked().GetBytes();
			Command.Bindings = std::span{Agent.Bindings}.first(Agent.BindingCount);
			Command.bFar = Agent.bFar;
			if (Submit(Slot, Command, Agent.RegisterOperation, false, 0, Progress)) { Agent.bRegisterSent = true; return true; }
			return false;
		}
	}
	return false;
}

bool FUtilityClientState::SubmitCommand(FUtilityClientProgress& Progress) noexcept
{
	FUtilityClientCommand* Selected = nullptr;
	for (auto& Item : Outbox)
	{
		if (!Item.bUsed) { continue; }
		if (!Valid(Item.Token) || Retiring(Item.Token.Slot)) { Item = {}; continue; }
		if (!Agents[Item.Token.Slot].Mirror.bRegistered) { continue; }
		if (!Selected || Item.Operation < Selected->Operation) { Selected = &Item; }
	}
	if (!Selected) { return false; }
	AIRuntime::FUtilityCommandView Command;
	Command.Kind = Selected->Kind;
	Command.Revision = Selected->Revision;
	if (Selected->Profile) { Command.ProfileBytes = Selected->Profile->GetCooked().GetBytes(); }
	Command.Facts = std::span{Selected->Facts}.first(Selected->FactCount);
	Command.Targets = std::span{Selected->Targets}.first(Selected->TargetCount);
	Command.TargetSequence = Selected->TargetSequence;
	Command.bFar = Selected->bFar;
	Command.bWake = Selected->bWake;
	if (Command.Kind == AIRuntime::EUtilityCommand::ReleaseCapture)
	{
		const auto* Item = Capture(Selected->Token.Slot);
		if (!Item || Item->View.LocalGeneration != Selected->CaptureLocalGeneration) { *Selected = {}; return false; }
		Command.CaptureGeneration = Item->View.ServerGeneration;
	}
	if (Submit(Selected->Token.Slot, Command, Selected->Operation, false, Selected->CaptureLocalGeneration, Progress))
	{
		*Selected = {};
		return true;
	}
	return false;
}

bool FUtilityClientState::SubmitObservation(FUtilityClientProgress& Progress) noexcept
{
	for (std::uint32_t Attempt = 0; Attempt < Agents.size(); ++Attempt)
	{
		const std::uint32_t Slot = AgentCursor++ % static_cast<std::uint32_t>(Agents.size());
		auto& Agent = Agents[Slot];
		if (!Agent.bUsed || !Agent.Mirror.bRegistered || Retiring(Slot) || Agent.bObservationSent) { continue; }
		AIRuntime::FUtilityCommandView Command;
		Command.Kind = AIRuntime::EUtilityCommand::ReadObservation;
		if (Submit(Slot, Command, 0, true, 0, Progress)) { Agent.bObservationSent = true; return true; }
		return false;
	}
	return false;
}

FUtilityClientResult FUtilityClientSession::Pump(FUtilityClientPumpLimits Limits, FUtilityClientProgress& Out) noexcept
{
	if (CloseRequested.load(std::memory_order_acquire)) { return {EUtilityClientStatus::Closed}; }
	FUtilityClientGate Lock(Gate);
	if (!Lock) { return {EUtilityClientStatus::Busy}; }
	if (CloseRequested.load(std::memory_order_acquire)) { return {EUtilityClientStatus::Closed}; }
	if (!State) { return {EUtilityClientStatus::NotPrepared}; }
	if (Limits.Receive > 4096 || Limits.Submit > 4096) { return {EUtilityClientStatus::InvalidInput}; }
	if (State->PumpOrdinal >= std::numeric_limits<std::uint64_t>::max() - 1
		|| State->Sequence == std::numeric_limits<std::uint64_t>::max()
		|| State->SnapshotRevision == std::numeric_limits<std::uint64_t>::max())
	{
		return {EUtilityClientStatus::IdentityExhausted};
	}
	FUtilityClientProgress Progress;
	Progress.bClosed = State->bClosed;
	if (!State->bClosed)
	{
		++State->PumpOrdinal;
		State->Receive(Limits, Progress);
		for (std::uint32_t Attempt = 0; Attempt < Limits.Submit && !State->bClosed; ++Attempt)
		{
			bool Submitted = false;
			constexpr auto LaneCount = static_cast<std::uint32_t>(EUtilityClientLane::Count);
			for (std::uint32_t Skipped = 0; Skipped < LaneCount; ++Skipped)
			{
				const auto LaneIndex = (static_cast<std::uint32_t>(State->NextLane) + Skipped) % LaneCount;
				switch (static_cast<EUtilityClientLane>(LaneIndex))
				{
					case EUtilityClientLane::Lifecycle: Submitted = State->SubmitLifecycle(Progress); break;
					case EUtilityClientLane::Command: Submitted = State->SubmitCommand(Progress); break;
					case EUtilityClientLane::Capture: Submitted = State->SubmitCapture(Progress); break;
					case EUtilityClientLane::Observation: Submitted = State->SubmitObservation(Progress); break;
					case EUtilityClientLane::Count: break;
				}
				if (Submitted)
				{
					State->NextLane = static_cast<EUtilityClientLane>((LaneIndex + 1) % LaneCount);
					break;
				}
			}
			if (!Submitted) { break; }
		}
	}
	for (std::uint32_t Slot = 0; Slot < State->Agents.size(); ++Slot)
	{
		if (State->Agents[Slot].bUsed)
		{
			++Progress.LiveAgents;
			Progress.RetiringAgents += State->Retiring(Slot) ? 1 : 0;
		}
	}
	for (const auto& Item : State->Outbox) { Progress.Queued += Item.bUsed ? 1 : 0; }
	Progress.Pending = State->PendingCount();
	Progress.bClosed = State->bClosed;
	Out = Progress;
	return {};
}
}
