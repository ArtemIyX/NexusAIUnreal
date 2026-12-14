#include "UtilityClientState.h"

namespace Nexus::Utility
{
void FUtilityClientState::Receive(FUtilityClientPumpLimits Limits, FUtilityClientProgress& Progress) noexcept
{
	for (std::uint32_t Attempt = 0; Attempt < Limits.Receive; ++Attempt)
	{
		AITransport::FRequestReply Terminal;
		const auto Status = Ports.Replies.TryReceive(Terminal);
		if (Status != AITransport::ETransportStatus::Success)
		{
			if (Status == AITransport::ETransportStatus::Closed) { bClosed = true; }
			break;
		}
		++Progress.Received;
		FUtilityClientPending* Matched = nullptr;
		for (auto& Item : Pending)
		{
			if (Item.bUsed && Item.Ticket == Terminal.Metadata.Ticket && Item.Sequence == Terminal.Metadata.Sequence)
			{
				Matched = &Item;
				break;
			}
		}
		if (!Matched) { ++Progress.StaleReplies; continue; }
		const FUtilityClientPending Record = *Matched;
		*Matched = {};
		if (!Valid(Record.Token)) { ++Progress.StaleReplies; continue; }
		auto& Agent = Agents[Record.Token.Slot];
		if (Record.Kind == AIRuntime::EUtilityCommand::ReadObservation) { Agent.bObservationSent = false; }
		if (Record.Kind == AIRuntime::EUtilityCommand::ReadCaptureChunk)
		{
			if (auto* Item = Capture(Record.Token.Slot); Item && Item->View.LocalGeneration == Record.CaptureLocalGeneration)
			{
				Item->bChunkSent = false;
			}
		}
		if (Terminal.Completion.Outcome != AITransport::ERequestOutcome::Completed)
		{
			bClosed = true;
			Ports.Requests.RequestClose();
			break;
		}
		AIRuntime::FUtilityCommandReply Reply;
		if (Terminal.Metadata.Route != AIRuntime::UtilityStageId
			|| Terminal.Metadata.Schema != static_cast<std::uint32_t>(AIRuntime::EUtilityWireSchema::Command)
			|| Terminal.Completion.Schema != static_cast<std::uint32_t>(AIRuntime::EUtilityWireSchema::Reply)
			|| AIRuntime::DecodeUtilityReply(Terminal.GetPayload(), Reply) != AIRuntime::ERuntimeStatus::Ready
			|| Reply.Kind != Record.Kind || Reply.Tick != Terminal.Completion.CompletionTick)
		{
			++Progress.StaleReplies;
			bClosed = true;
			Ports.Requests.RequestClose();
			break;
		}
		ApplyReply(Record, Reply, Progress);
	}
}

void FUtilityClientState::ApplyReply(FUtilityClientPending Record, const AIRuntime::FUtilityCommandReply& Reply,
	FUtilityClientProgress& Progress) noexcept
{
	auto& Agent = Agents[Record.Token.Slot];
	const AIRuntime::FAgentSourceKey Source{Binding.Requester.Id, Binding.Requester.Generation, Binding.Pair.Generation};
	if (Reply.Decision.Key.Source != Source || Reply.Decision.Key.Id != Agent.Generation
		|| (Record.Kind == AIRuntime::EUtilityCommand::Register
			? (Reply.Status == AIRuntime::ERuntimeStatus::Ready && Reply.Decision.Key.Incarnation == 0)
			: Reply.Decision.Key.Incarnation != Record.Incarnation))
	{
		++Progress.StaleReplies;
		return;
	}
	if (Record.Kind == AIRuntime::EUtilityCommand::Register)
	{
		if (Reply.Decision.Key.Incarnation != 0)
		{
			Agent.Mirror.Agent = Reply.Decision.Key;
			Agent.Mirror.bRegistered = true;
		}
		else
		{
			Agent.bRegisterFailed = true;
		}
		Agent.Profile.reset();
	}
	if (Retiring(Record.Token.Slot))
	{
		if (Record.Kind == AIRuntime::EUtilityCommand::Remove
			&& (Reply.Status == AIRuntime::ERuntimeStatus::Ready || Reply.Status == AIRuntime::ERuntimeStatus::StaleAgent))
		{
			DropAgent(Record.Token.Slot);
		}
		else if (Record.Kind == AIRuntime::EUtilityCommand::Remove)
		{
			Agent.bRemoveSent = false;
		}
		return;
	}
	if (!Record.bAutomatic && Record.Operation >= Agent.Mirror.LastUserOperation)
	{
		Agent.Mirror.LastUserOperation = Record.Operation;
		Agent.Mirror.LastUserStatus = Reply.Status;
		Agent.Mirror.LastUserDetail = Reply.Detail;
	}
	if (Record.Kind >= AIRuntime::EUtilityCommand::ArmCapture)
	{
		const auto* Item = Capture(Record.Token.Slot);
		if (!Item || (Record.Kind == AIRuntime::EUtilityCommand::ArmCapture
			? (!Item->View.bArming || Item->PendingGeneration != Record.CaptureLocalGeneration)
			: (Item->View.LocalGeneration != Record.CaptureLocalGeneration
				|| Item->View.ServerGeneration != Record.CaptureServerGeneration)))
		{
			++Progress.StaleReplies;
			return;
		}
		ApplyCapture(Record, Reply);
		return;
	}
	if (Agent.Mirror.bRegistered && Reply.Status == AIRuntime::ERuntimeStatus::Ready && Reply.Tick >= Agent.Mirror.Tick)
	{
		Agent.Mirror.Observation = Reply.Decision.Observation;
		Agent.Mirror.Tick = Reply.Tick;
	}
}
}
