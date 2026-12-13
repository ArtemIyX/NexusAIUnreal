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
		auto& PendingReply = CommandReplies[Position];
		PendingReply = {};
		auto& Reply = PendingReply.Reply;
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
		if (Command.Kind >= EUtilityCommand::ArmCapture)
		{
			if (Request.ReplyCapacity < UtilityCaptureReplyHeaderBytes) { continue; }
			Reply.Capture.Generation = Command.CaptureGeneration;
			PendingReply.CaptureOffset = Command.CaptureOffset;
			PendingReply.CaptureLength = Command.CaptureLength;
		}
		Reply.Decision.Key.Id = Command.LogicalId;
		Reply.Decision.Key.Incarnation = Command.Incarnation;
		const FAgentRegistration Registration{Reply.Decision.Key.Source, Command.LogicalId};
		std::size_t Index = State.Agents.size();
		Utility::FUtilityRuntimeProfileLease Profile;
		const bool bClearProfile = Command.Kind == EUtilityCommand::SelectRevision && Command.Revision.Profile == 0 && Command.Revision.Revision == 0;
		if (bClearProfile && Request.bHasSnapshot) { Reply.Status = ERuntimeStatus::InvalidConfiguration; continue; }
		if ((Command.Kind == EUtilityCommand::Register || Command.Kind == EUtilityCommand::SelectRevision) && !bClearProfile)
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
			Reply.Detail = ValidateMappedProfile(Registration.Source, Registration.LogicalId, *Profile);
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
				State.RemoveAgentAt(Index, Context.Tick());
				break;
			}
			case EUtilityCommand::SelectRevision:
			{
				const auto Effective = Slot.Kernel.SelectInputProfile(Profile);
				Reply.Detail = ValidateMappedProfile(State.Agents[Index].Key.Source, State.Agents[Index].Key.Id, *Effective);
				if (!Reply.Detail) { Slot.Preferred = std::move(Profile); Slot.Kernel.Wake(); }
				break;
			}
			case EUtilityCommand::SetFacts: Reply.Detail = SetExternalFacts(Index, State.Agents[Index].Key, *Slot.Kernel.SelectInputProfile(Slot.Preferred), Command.Facts, Command.bWake); break;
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
			case EUtilityCommand::ArmCapture:
			{
				FUtilityCaptureToken Token;
				Reply.Status = Captures ? Captures->Arm(Reply.Decision.Key, Index, Token) : ERuntimeStatus::CapacityExceeded;
				if (Reply.Status == ERuntimeStatus::Ready) { Reply.Capture.Generation = Token.Generation; }
				break;
			}
			case EUtilityCommand::ReleaseCapture:
				Reply.Status = Captures ? Captures->Release({Reply.Decision.Key, Command.CaptureGeneration}) : ERuntimeStatus::StaleCapture;
				break;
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
		auto& PendingReply = CommandReplies[Position];
		auto& Reply = PendingReply.Reply;
		const bool bCapture = Reply.Kind >= EUtilityCommand::ArmCapture;
		if (Request.ReplyCapacity < (bCapture ? UtilityCaptureReplyHeaderBytes : UtilityProtocolReplyBytes))
		{
			const auto Status = Context.CompleteRequest(Request.Key, static_cast<std::uint32_t>(EUtilityWireSchema::Reply), {}, {},
				AITransport::ERequestOutcome::HandlerFailed);
			if (Status != ERuntimeStatus::Ready) { return Status; }
			continue;
		}
		if (Reply.Kind == EUtilityCommand::ReadCaptureChunk && Reply.Status == ERuntimeStatus::Ready)
		{
			Reply.Status = Captures ? Captures->Read({Reply.Decision.Key, Reply.Capture.Generation}, PendingReply.CaptureOffset,
				PendingReply.CaptureLength, Request.ReplyCapacity, Reply.Capture, Reply.Decision, Reply.Detail) : ERuntimeStatus::StaleCapture;
		}
		if (Reply.Status == ERuntimeStatus::Ready && Reply.Kind != EUtilityCommand::Remove && !bCapture)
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
		std::array<std::byte, AITransport::MaxInlinePayloadBytes> Bytes;
		std::size_t Written = 0;
		const auto Encoded = EncodeUtilityReply(Reply, Bytes, Written);
		if (Encoded != ERuntimeStatus::Ready) { return Encoded; }
		const auto Status = Context.CompleteRequest(Request.Key, static_cast<std::uint32_t>(EUtilityWireSchema::Reply), std::span{Bytes}.first(Written));
		if (Status != ERuntimeStatus::Ready) { return Status; }
	}
	return ERuntimeStatus::Ready;
}
}
