#include "AIRuntime/RuntimeUtilityProtocol.h"
#include "RuntimeInstanceState.h"

#include <algorithm>

namespace Nexus::AIRuntime
{
void FRuntimeUtilityState::CaptureCatalog(std::uint64_t Tick) noexcept
{
	if (Mode == EMode::Replay)
	{
		while (ReplayVisibility < VisibilityCount && Visibility[ReplayVisibility].Tick <= Tick)
		{
			VisiblePrefix = Visibility[ReplayVisibility++].PublishedPrefix;
		}
		return;
	}
	const std::uint32_t Prefix = Catalog->PublishedCount();
	if (Mode == EMode::Recording && Prefix != VisiblePrefix)
	{
		Visibility[VisibilityCount++] = {Tick, Prefix};
	}
	VisiblePrefix = Prefix;
}

ERuntimeStatus FRuntimeUtilityState::ApplyCommands(FInstanceState& State, FStageContext& Context) noexcept
{
	const auto AdmittedRequests = Context.Requests();
	if (AdmittedRequests.size() > CommandReplies.size()) { return ERuntimeStatus::CapacityExceeded; }
	FUtilityCommandScratch Scratch{};
	for (std::size_t Position = 0; Position < AdmittedRequests.size(); ++Position)
	{
		const auto& Request = AdmittedRequests[Position];
		auto& Reply = CommandReplies[Position];
		Reply = {};
		Reply.Tick = Context.Tick();
		Reply.Decision.Key.Source = {Request.Key.Source, Request.Key.Generation, Request.Key.Connection};
		if (Request.ReplyCapacity < UtilityProtocolReplyBytes) { continue; }
		FUtilityCommandView Command;
		if (Request.Schema != static_cast<std::uint32_t>(EUtilityWireSchema::Command)
			|| DecodeUtilityCommand(Request.Payload, Request.SnapshotBytes, Scratch, Command) != ERuntimeStatus::Ready)
		{
			Reply.Status = ERuntimeStatus::InvalidConfiguration;
			continue;
		}
		Reply.Kind = Command.Kind;
		Reply.Decision.Key.Id = Command.LogicalId;
		Reply.Decision.Key.Incarnation = Command.Incarnation;
		const FAgentRegistration Registration{Reply.Decision.Key.Source, Command.LogicalId};
		std::size_t Index = State.Agents.size();
		Utility::FUtilityRuntimeProfileLease Profile;
		if (Command.Kind == EUtilityCommand::Register || Command.Kind == EUtilityCommand::SelectRevision)
		{
			if (!Request.bHasSnapshot || Request.SnapshotSchema != static_cast<std::uint32_t>(EUtilityWireSchema::Profile))
			{
				Reply.Status = ERuntimeStatus::InvalidConfiguration; continue;
			}
			const auto Found = Catalog->Find(Command.Revision, Command.ProfileBytes, VisiblePrefix, Profile);
			if (Found != EUtilityPublicationStatus::Ready) { Reply.Status = PublicationStatus(Found); continue; }
		}
		if (Command.Kind == EUtilityCommand::Register)
		{
			Reply.Status = State.FindAgentSlot(Registration, Index);
			if (Reply.Status != ERuntimeStatus::Ready) { continue; }
			Utility::FUtilityAgentKernel Candidate;
			Reply.Detail = Candidate.Prepare(Profile, Command.Bindings);
			if (Reply.Detail) { Reply.Status = ERuntimeStatus::UtilityFailure; continue; }
			auto& Slot = Slots[Index];
			Slot.Kernel = std::move(Candidate); Slot.Preferred = Profile; Slot.bFar = Command.bFar;
			FAgentRegistrationResult Registered;
			State.CommitAgent(Index, Registration, true, Registered);
			State.Agents[Index].bConnectionOwned = true;
			Reply.Decision.Key = Registered.Key;
			continue;
		}
		for (std::size_t Agent = 0; Agent < State.Agents.size(); ++Agent)
		{
			if (State.Agents[Agent].bOccupied && State.Agents[Agent].bUtility && State.Agents[Agent].Key == Reply.Decision.Key)
			{
				Index = Agent; break;
			}
		}
		if (Index == State.Agents.size()) { Reply.Status = ERuntimeStatus::StaleAgent; continue; }
		auto& Slot = Slots[Index];
		switch (Command.Kind)
		{
			case EUtilityCommand::Remove:
			{
				State.RemoveAgentAt(Index);
				break;
			}
			case EUtilityCommand::SelectRevision: Slot.Preferred = std::move(Profile); Slot.Kernel.Wake(); break;
			case EUtilityCommand::SetFacts: Reply.Detail = Slot.Kernel.SetFacts(*Slot.Kernel.SelectInputProfile(Slot.Preferred), Command.Facts, Command.bWake); break;
			case EUtilityCommand::ReplaceTargets:
				if (!Request.bHasSnapshot || Request.SnapshotSchema != static_cast<std::uint32_t>(EUtilityWireSchema::Targets))
				{
					Reply.Status = ERuntimeStatus::InvalidConfiguration; break;
				}
				Reply.Detail = Slot.Kernel.SetTargets(*Slot.Kernel.SelectInputProfile(Slot.Preferred), Command.TargetSequence, Command.Targets);
				break;
			case EUtilityCommand::Wake: Slot.Kernel.Wake(); break;
			case EUtilityCommand::Complete: Slot.Kernel.Complete(Context.Tick()); break;
			case EUtilityCommand::SetFar: Slot.bFar = Command.bFar; break;
			default: break;
		}
		if (Reply.Detail) { Reply.Status = ERuntimeStatus::UtilityFailure; }
	}
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeUtilityState::CompleteCommands(FInstanceState& State, FStageContext& Context) noexcept
{
	const auto AdmittedRequests = Context.Requests();
	for (std::size_t Position = 0; Position < AdmittedRequests.size(); ++Position)
	{
		const auto& Request = AdmittedRequests[Position];
		auto& Reply = CommandReplies[Position];
		if (Request.ReplyCapacity < UtilityProtocolReplyBytes)
		{
			const auto Status = Context.CompleteRequest(Request.Key, static_cast<std::uint32_t>(EUtilityWireSchema::Reply), {}, {},
				AITransport::ERequestOutcome::HandlerFailed);
			if (Status != ERuntimeStatus::Ready) { return Status; }
			continue;
		}
		if (Reply.Status == ERuntimeStatus::Ready && Reply.Kind != EUtilityCommand::Remove)
		{
			bool bFound = false;
			for (std::size_t Index = 0; Index < State.Agents.size(); ++Index)
			{
				if (State.Agents[Index].bOccupied && State.Agents[Index].bUtility && State.Agents[Index].Key == Reply.Decision.Key)
				{
					bFound = true;
					auto& Slot = Slots[Index];
					Reply.Decision = Slot.LastDecision;
					Reply.Decision.Key = State.Agents[Index].Key;
					Reply.Decision.Observation = Slot.Kernel.ReadObservation();
					if (Slot.LastError) { Reply.Status = ERuntimeStatus::UtilityFailure; Reply.Detail = Slot.LastError; }
					break;
				}
			}
			if (!bFound && Reply.Kind == EUtilityCommand::ReadObservation) { Reply.Status = ERuntimeStatus::StaleAgent; }
		}
		std::array<std::byte, UtilityProtocolReplyBytes> Bytes;
		std::size_t Written = 0;
		const auto Encoded = EncodeUtilityReply(Reply, Bytes, Written);
		if (Encoded != ERuntimeStatus::Ready) { return Encoded; }
		const auto Status = Context.CompleteRequest(Request.Key, static_cast<std::uint32_t>(EUtilityWireSchema::Reply), Bytes);
		if (Status != ERuntimeStatus::Ready) { return Status; }
	}
	return ERuntimeStatus::Ready;
}
}
