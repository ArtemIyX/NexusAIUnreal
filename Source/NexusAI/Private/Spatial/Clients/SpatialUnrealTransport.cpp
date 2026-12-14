#include "SpatialUnrealClientState.h"
#include "Logging/LogMacros.h"
#include <algorithm>
#include <limits>

DEFINE_LOG_CATEGORY_STATIC(LogNexusSpatialClientTransport, Log, All);

namespace Nexus::Spatial::UnrealClient
{
AIRuntime::EProviderStatus ProviderStatus(ESpatialStatus Status) noexcept
{
	using AIRuntime::EProviderStatus;
	switch (Status)
	{
	case ESpatialStatus::Ready: return EProviderStatus::Ready;
	case ESpatialStatus::Empty: return EProviderStatus::Empty;
	case ESpatialStatus::Unavailable: return EProviderStatus::Unavailable;
	case ESpatialStatus::StaleRevision: return EProviderStatus::StaleRevision;
	// Runtime owns lifecycle expiry/cancellation; external backend failures remain terminal failures.
	default: return EProviderStatus::Failed;
	}
}
bool Decode(FLink& Link, FWork& Work, AIRuntime::FSpatialLargeProviderRequest& Out) noexcept
{
	return AIRuntime::DecodeSpatialLargeProviderRequest(std::span{Work.Message.Payload}.first(Work.Message.PayloadBytes),
		Link.Scratch, Out) == AIRuntime::ERuntimeStatus::Ready;
}
void ResetWork(FState& State, FLink& Link, FWork& Work) noexcept
{
	if (Work.Phase == EWorkPhase::NativePending && State.Physics)
	{
		FNativeCall Call(State);
		State.Physics->RequestCancel(Work.NativeTicket);
		static_cast<void>(State.Physics->PollRays(Work.NativeTicket, Link.Hits));
	}
	Work.Snapshot.Reset();
	Work.Phase = EWorkPhase::Free;
	Work.ResultBytes = 0;
}
namespace
{
void RejectProtocol(FLink& Link) noexcept
{
	if (!Link.bProtocolFailed)
	{
		UE_LOG(LogNexusSpatialClientTransport, Error, TEXT("Spatial native client rejected an invalid provider message or response."));
	}
	Link.bProtocolFailed = true;
}
bool SendControl(FLink& Link) noexcept
{
	if (!Link.bDirty || Link.bControlPending || Link.NextSequence == UINT64_MAX) { return false; }
	AIRuntime::FSpatialCommandView Command;
	Command.Kind = AIRuntime::ESpatialCommand::ActivateProvider;
	Command.Provider = Link.Ports.Descriptor.Id; Command.bActivate = Link.bWantActive; Command.bReplace = Link.bReplace;
	std::array<std::byte, 4096> Bytes;
	AIRuntime::FSpatialCommandSizes Sizes;
	if (AIRuntime::EncodeSpatialCommand(Command, Bytes, {}, Sizes) != AIRuntime::ERuntimeStatus::Ready)
	{
		RejectProtocol(Link); return false;
	}
	const auto Status = Link.Ports.Requests.TryRequest({Link.NextSequence, 0, AIRuntime::SpatialStageId,
		static_cast<std::uint32_t>(AIRuntime::ESpatialWireSchema::Command), std::span{Bytes}.first(Sizes.PayloadBytes)},
		nullptr, Link.ControlTicket);
	if (Status != AITransport::ETransportStatus::Success) { return false; }
	Link.ControlSequence = Link.NextSequence++; Link.bControlPending = true;
	Link.bSentActive = Link.bWantActive; Link.bDirty = false; Link.bReplace = false;
	return true;
}
bool SendWork(FLink& Link, FWork& Work) noexcept
{
	if (Link.NextSequence == UINT64_MAX || (Work.Phase != EWorkPhase::Owned && Work.Phase != EWorkPhase::Result)) { return false; }
	const bool bAck = Work.Phase == EWorkPhase::Owned;
	AIRuntime::FSpatialQueryCommandView Command;
	Command.Kind = bAck ? AIRuntime::ESpatialQueryCommand::ProviderAck : AIRuntime::ESpatialQueryCommand::ProviderResult;
	Command.ProviderKey = Work.Key; Command.Capability = Work.Capability; Command.ProviderSchema = Link.Ports.Descriptor.ResultSchema;
	Command.Revision = Work.Revision; Command.Outcome = Work.Outcome;
	Command.Result = bAck ? std::span<const std::byte>{} : std::span{Work.Result}.first(Work.ResultBytes);
	std::array<std::byte, 4096> Payload;
	std::array<std::byte, AIRuntime::SpatialQueryMaxResultBytes> Snapshot;
	AIRuntime::FSpatialCommandSizes Sizes;
	if (AIRuntime::EncodeSpatialQueryCommand(Command, Payload, Snapshot, Sizes) != AIRuntime::ERuntimeStatus::Ready)
	{
		RejectProtocol(Link); return false;
	}
	if (Sizes.SnapshotBytes != 0 && !Work.Snapshot.IsValid())
	{
		if (Link.SnapshotRevision == UINT64_MAX) { return false; }
		if (Link.Results.TryPublish(ResultSchema, Link.SnapshotRevision, std::span{Snapshot}.first(Sizes.SnapshotBytes))
			!= AITransport::ETransportStatus::Success) { return false; }
		++Link.SnapshotRevision;
		if (Link.Results.TryAcquireLatest(Work.Snapshot) != AITransport::ETransportStatus::Success) { return false; }
	}
	const auto Status = Link.Ports.Requests.TryRequest({Link.NextSequence, 0, AIRuntime::SpatialStageId,
		static_cast<std::uint32_t>(AIRuntime::ESpatialQueryWireSchema::Command), std::span{Payload}.first(Sizes.PayloadBytes)},
		Work.Snapshot.IsValid() ? &Work.Snapshot : nullptr, Work.Ticket);
	if (Status != AITransport::ETransportStatus::Success) { return false; }
	Work.Sequence = Link.NextSequence++; Work.Phase = bAck ? EWorkPhase::AwaitAck : EWorkPhase::AwaitResult;
	Work.Snapshot.Reset();
	return true;
}
void DrainReplies(FState& State, FLink& Link, std::uint32_t& Budget, FSpatialUnrealClientProgress& Progress) noexcept
{
	while (Budget != 0)
	{
		AITransport::FRequestReply Reply;
		if (Link.Ports.Replies.TryReceive(Reply) != AITransport::ETransportStatus::Success) { break; }
		--Budget; ++Progress.Replies;
		const bool bCompleted = Reply.Completion.Outcome == AITransport::ERequestOutcome::Completed && !Reply.Snapshot.IsValid();
		if (Link.bControlPending && Reply.Metadata.Ticket == Link.ControlTicket && Reply.Metadata.Sequence == Link.ControlSequence)
		{
			AIRuntime::FSpatialCommandReply Value;
			const bool bValid = bCompleted && Reply.Metadata.Schema == static_cast<std::uint32_t>(AIRuntime::ESpatialWireSchema::Command)
				&& Reply.Completion.Schema == static_cast<std::uint32_t>(AIRuntime::ESpatialWireSchema::Reply)
				&& AIRuntime::DecodeSpatialReply(Reply.GetPayload(), Value) == AIRuntime::ERuntimeStatus::Ready
				&& Value.Kind == AIRuntime::ESpatialCommand::ActivateProvider;
			if (!bValid || Value.Result.Status != AIRuntime::ERuntimeStatus::Ready) { RejectProtocol(Link); }
			Link.bControlPending = false;
			continue;
		}
		bool bMatched = false;
		for (FWork& Work : Link.Work)
		{
			if ((Work.Phase != EWorkPhase::AwaitAck && Work.Phase != EWorkPhase::AwaitResult)
				|| Reply.Metadata.Ticket != Work.Ticket || Reply.Metadata.Sequence != Work.Sequence) { continue; }
			bMatched = true;
			AIRuntime::FSpatialQueryCommandReply Value;
			const bool bAck = Work.Phase == EWorkPhase::AwaitAck;
			const bool bValid = bCompleted && Reply.Metadata.Schema == static_cast<std::uint32_t>(AIRuntime::ESpatialQueryWireSchema::Command)
				&& Reply.Completion.Schema == static_cast<std::uint32_t>(AIRuntime::ESpatialQueryWireSchema::Reply)
				&& AIRuntime::DecodeSpatialQueryReply(Reply.GetPayload(), Value) == AIRuntime::ERuntimeStatus::Ready
				&& Value.Kind == (bAck ? AIRuntime::ESpatialQueryCommand::ProviderAck : AIRuntime::ESpatialQueryCommand::ProviderResult);
			if (!bValid) { RejectProtocol(Link); }
			if (bValid && Value.Result.Status == AIRuntime::ERuntimeStatus::Ready && bAck)
			{
				Work.Phase = EWorkPhase::Native;
			}
			else { ResetWork(State, Link, Work); }
			break;
		}
		if (!bMatched) { RejectProtocol(Link); }
	}
}
}
void PumpTransport(FState& State, FSpatialUnrealClientProgress& Progress) noexcept
{
	std::uint32_t Replies = 32, Pops = 8, Sends = 16;
	for (FLink& Link : State.Links) { DrainReplies(State, Link, Replies, Progress); }
	for (std::size_t Index = 0; Index < State.Links.size(); ++Index)
	{
		FLink& Link = State.Links[(State.LinkCursor + Index) % State.Links.size()];
		if (Sends != 0 && SendControl(Link)) { --Sends; ++Progress.Sent; }
		for (std::size_t Offset = 0; Offset < WorkSlots; ++Offset)
		{
			FWork& Work = Link.Work[(Link.Cursor + Offset) % WorkSlots];
			if (Pops != 0 && Work.Phase == EWorkPhase::Free)
			{
				if (Link.Ports.Consumer.TryReceive(Work.Message) == AITransport::ETransportStatus::Success)
				{
					--Pops; ++Progress.Popped;
					AIRuntime::FSpatialLargeProviderRequest Request;
					const auto Binding = Link.Ports.Requests.GetBinding();
					if (Work.Message.Header.Schema != RequestSchema || Work.Message.Header.Source != Binding.Responder
						|| Work.Message.Header.Destination != Binding.Requester || !Decode(Link, Work, Request)
						|| Request.Schema != RequestSchema || Request.Key.Provider != Link.Ports.Descriptor.Id
						|| (Request.Capability & Link.Ports.Descriptor.Capabilities) != Request.Capability)
					{
						RejectProtocol(Link); continue;
					}
					Work.Key = Request.Key; Work.Revision = Request.Revision; Work.Capability = Request.Capability;
					Work.Expiry = Request.ExpiryTick; Work.Epoch = Link.Epoch; Work.Phase = EWorkPhase::Owned;
					Work.Outcome = AIRuntime::EProviderStatus::Ready; Work.ResultBytes = 0;
				}
			}
			if (Sends != 0 && SendWork(Link, Work)) { --Sends; ++Progress.Sent; }
		}
		Link.Cursor = (Link.Cursor + 1) % WorkSlots;
	}
	State.LinkCursor = (State.LinkCursor + 1) % State.Links.size();
}
}
