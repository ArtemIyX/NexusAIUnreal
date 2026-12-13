#pragma once
#include "AIRuntime/RuntimeInstance.h"
#include "AIRuntime/RuntimeAttentionProtocol.h"
#include "AIRuntime/RuntimeBeliefsProtocol.h"
#include "AIRuntime/RuntimeHearingProtocol.h"
#include "AIRuntime/RuntimeStimulusProtocol.h"
#include "AIRuntime/RuntimeVisionProtocol.h"
#include <array>

namespace Nexus::AIRuntime::Tests
{
struct FCognitionPort
{
	AITransport::FRequestChannel Channel;
	AITransport::FRequestProducer Producer;
	AITransport::FReplyConsumer Replies;
	AITransport::FRequestReply Reply;
	AITransport::FSnapshotStore Snapshots;
	std::uint64_t Sequence = 0, SnapshotRevision = 0;
	bool Prepare(FRuntimeInstance& Runtime, FRuntimeOwner Owner, std::uint64_t Id, std::uint32_t TraceRecords = 32) noexcept
	{
		AITransport::FRequestLimits Limits; Limits.MaxOutstanding = 8; Limits.RequestQueueSlots = 8; Limits.CancelQueueSlots = 8;
		Limits.MaxSnapshotBytes = 65536; Limits.InputSnapshotClones = 0; Limits.TraceRecords = TraceRecords;
		AITransport::FRequestReader Reader; AITransport::FReplyWriter Writer;
		return Channel.Prepare(Limits, {80, Id, 0}, {80, Id, 1}, {80, 99, 1}) == AITransport::ETransportStatus::Success
			&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == AITransport::ETransportStatus::Success
			&& Snapshots.Prepare({4, 65536, 32, 1024 * 1024}) == AITransport::ETransportStatus::Success
			&& Runtime.AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) == ERuntimeStatus::Ready;
	}
	bool Send(std::uint64_t Route, std::uint32_t Schema, std::span<const std::byte> Bytes, std::uint64_t Target = 0, const AITransport::FSnapshotLease* Input = nullptr) noexcept
	{
		AITransport::FRequestTicket Ticket;
		if (Producer.TryRequest({Sequence + 1, Target, Route, Schema, Bytes}, Input, Ticket) != AITransport::ETransportStatus::Success) { return false; }
		++Sequence; return true;
	}
	bool Send(const FRuntimeAttentionCommand& Command, std::uint64_t Target = 0) noexcept
	{
		std::array<std::byte, AttentionCommandBytes> Bytes; std::size_t Written = 0;
		return EncodeAttentionCommand(Command, Bytes, Written) == ERuntimeStatus::Ready && Send(AttentionStageId, AttentionCommandSchema, std::span{Bytes}.first(Written), Target);
	}
	bool Send(const FRuntimeBeliefsCommand& Command, std::uint64_t Target = 0) noexcept
	{
		std::array<std::byte, BeliefsCommandBytes> Bytes; std::size_t Written = 0;
		return EncodeBeliefsCommand(Command, Bytes, Written) == ERuntimeStatus::Ready && Send(BeliefsStageId, BeliefsCommandSchema, std::span{Bytes}.first(Written), Target);
	}
	bool Send(const FHearingCommandView& Command, std::uint64_t Target = 0) noexcept
	{
		std::array<std::byte, 4096> Bytes; std::size_t Written = 0;
		return EncodeHearingCommand(Command, Bytes, Written) == ERuntimeStatus::Ready && Send(HearingStageId, HearingCommandSchema, std::span{Bytes}.first(Written), Target);
	}
	bool Send(const FStimulusCommandView& Command, std::uint64_t Target = 0) noexcept
	{
		std::array<std::byte, 4096> Bytes; std::array<std::byte, 65536> Snapshot;
		std::size_t Written = 0, SnapshotBytes = 0;
		if (EncodeStimulusCommand(Command, Bytes, Snapshot, Written, SnapshotBytes) != ERuntimeStatus::Ready) { return false; }
		AITransport::FSnapshotLease Input;
		if (SnapshotBytes && (Snapshots.TryPublish(StimulusCommandSchema, ++SnapshotRevision, std::span{Snapshot}.first(SnapshotBytes)) != AITransport::ETransportStatus::Success
			|| Snapshots.TryAcquireLatest(Input) != AITransport::ETransportStatus::Success)) { return false; }
		return Send(StimulusStageId, StimulusCommandSchema, std::span{Bytes}.first(Written), Target, Input.IsValid() ? &Input : nullptr);
	}
	bool Send(const FVisionCommandView& Command, std::uint64_t Target = 0) noexcept
	{
		std::array<std::byte, 4096> Bytes; std::array<std::byte, 65536> Snapshot;
		std::size_t Written = 0, SnapshotBytes = 0;
		if (EncodeVisionCommand(Command, Bytes, Snapshot, Written, SnapshotBytes) != ERuntimeStatus::Ready) { return false; }
		AITransport::FSnapshotLease Input;
		if (SnapshotBytes && (Snapshots.TryPublish(VisionCommandSchema, ++SnapshotRevision, std::span{Snapshot}.first(SnapshotBytes)) != AITransport::ETransportStatus::Success
			|| Snapshots.TryAcquireLatest(Input) != AITransport::ETransportStatus::Success)) { return false; }
		return Send(VisionStageId, VisionCommandSchema, std::span{Bytes}.first(Written), Target, Input.IsValid() ? &Input : nullptr);
	}
	bool Receive(FHearingCommandReply& Out) noexcept
	{
		return Replies.TryReceive(Reply) == AITransport::ETransportStatus::Success && Reply.Completion.Outcome == AITransport::ERequestOutcome::Completed
			&& DecodeHearingReply(Reply.GetPayload(), Out) == ERuntimeStatus::Ready;
	}
	bool Receive(FRuntimeAttentionReply& Out) noexcept
	{
		return Replies.TryReceive(Reply) == AITransport::ETransportStatus::Success && Reply.Completion.Outcome == AITransport::ERequestOutcome::Completed
			&& DecodeAttentionReply(Reply.GetPayload(), Out) == ERuntimeStatus::Ready;
	}
	bool Receive(FRuntimeBeliefsReply& Out) noexcept
	{
		return Replies.TryReceive(Reply) == AITransport::ETransportStatus::Success && Reply.Completion.Outcome == AITransport::ERequestOutcome::Completed
			&& DecodeBeliefsReply(Reply.GetPayload(), Out) == ERuntimeStatus::Ready;
	}
	bool Receive(FStimulusCommandReply& Out) noexcept
	{
		return Replies.TryReceive(Reply) == AITransport::ETransportStatus::Success && Reply.Completion.Outcome == AITransport::ERequestOutcome::Completed
			&& DecodeStimulusReply(Reply.GetPayload(), Out) == ERuntimeStatus::Ready;
	}
};
struct FCognitionSolidProvider
{
	FCognitionPort Input;
	AITransport::FOwnedMessageLane Lane;
	AITransport::FOwnedMessageConsumer Consumer;
	FProviderDataLease Context;
	FVisionProviderHandle Handle;
	std::uint64_t Dispatches = 0;
	bool Prepare(FRuntimeInstance& Runtime, FRuntimeOwner Owner) noexcept
	{
		AITransport::FOwnedMessageProducer Producer;
		const std::array<std::byte, 2> Revision{std::byte{1}, std::byte{20}};
		const FProviderDescriptor Descriptor{20, EProviderMode::ExternalAsync, 1, EProviderUnits::Metres, {20, 1, 20}, VisionSolidRequestSchema, VisionSolidResultSchema, 4};
		return Input.Prepare(Runtime, Owner, 20) && Lane.Prepare({4, 32768, 1024 * 1024}, {80, 99, 1}, {80, 20, 1}) == AITransport::ETransportStatus::Success
			&& Lane.OpenRoles(Producer, Consumer) == AITransport::ETransportStatus::Success
			&& FProviderData::Prepare(VisionProviderContextSchema, Revision, {}, Context) == EProviderStatus::Ready
			&& Runtime.AttachVisionProvider(Owner, Descriptor, Context, std::move(Producer), Handle) == ERuntimeStatus::Ready;
	}
	bool Pump() noexcept
	{
		AITransport::FOwnedMessage Message;
		for (unsigned Index = 0; Index < 4; ++Index)
		{
			const auto Status = Consumer.TryReceive(Message);
			if (Status == AITransport::ETransportStatus::Empty) { return true; }
			if (Status != AITransport::ETransportStatus::Success) { return false; }
			std::array<Vision::FVisionRayRequest, 8> Requests; std::array<Vision::FVisionRayResult, 8> Results;
			FVisionProviderRequestView Request;
			if (DecodeVisionProviderRequest(std::span{Message.Payload}.first(Message.PayloadBytes), {Requests, {}, Results, {}}, Request) != ERuntimeStatus::Ready) { return false; }
			for (std::size_t Ray = 0; Ray < Request.Solid.size(); ++Ray) { Results[Ray] = {Request.Solid[Ray].Sequence, Vision::EVisionRayOutcome::Clear, 1}; }
			FVisionProviderResultView Result; Result.Key = Request.Record.Key; Result.Capability = 1; Result.Schema = VisionSolidResultSchema;
			Result.Outcome = EProviderStatus::Ready; Result.ContextRevision = Context->GetRevision(); Result.Solid = std::span{Results}.first(Request.Solid.size());
			std::array<std::byte, 4096> Bytes; std::size_t Written = 0;
			if (EncodeVisionProviderResult(Result, Bytes, Written) != ERuntimeStatus::Ready || !Input.Send(VisionStageId, VisionSolidResultSchema, std::span{Bytes}.first(Written))) { return false; }
			++Dispatches;
		}
		return false;
	}
	bool Drain() noexcept
	{
		for (unsigned Index = 0; Index < 8; ++Index)
		{
			const auto Status = Input.Replies.TryReceive(Input.Reply);
			if (Status == AITransport::ETransportStatus::Empty) { return true; }
			if (Status != AITransport::ETransportStatus::Success || Input.Reply.Completion.Outcome != AITransport::ERequestOutcome::Completed) { return false; }
		}
		return false;
	}
};
inline FHearingCommandView CognitionListener()
{
	FHearingCommandView Command; Command.Kind = EHearingCommand::RegisterListener; Command.ListenerId = 7;
	Command.Sample.Tick = 1; Command.Sample.Revision = 1; Command.Sample.Reception.SampleTimeUs = 14285;
	Command.Sample.Reception.EnvironmentDb = -100; Command.Sample.Reception.ThresholdDb = 0; return Command;
}
inline FRuntimeAttentionCommand CognitionRegister(FHearingListenerKey Listener, std::uint64_t Id = 77, std::uint64_t Tick = 2)
{
	FRuntimeAttentionCommand Command; Command.Kind = ERuntimeAttentionCommand::RegisterAudience; Command.Audience.Id = Id;
	Command.HearingListener = Listener; Command.Sample.Tick = Tick; return Command;
}
}
