#pragma once
#include "AIRuntime/RuntimeStimulusProtocol.h"
#include "AIRuntime/RuntimeInstance.h"
#include "AITransport/SnapshotStore.h"
#include <algorithm>
#include <array>
#include <cstdio>

namespace Nexus::AIRuntime::Tests
{
struct FStimulusTestClient
{
	AITransport::FRequestChannel Channel;
	AITransport::FRequestProducer Requests;
	AITransport::FReplyConsumer Replies;
	AITransport::FRequestReader Reader;
	AITransport::FReplyWriter Writer;
	AITransport::FSnapshotStore Inputs;
	std::array<std::byte, 65536> CachedSnapshot{};
	std::array<std::byte, 4096> ReplyBytes{};
	std::size_t CachedBytes = 0;
	std::uint64_t Sequence = 1, SnapshotRevision = 1;
	FAgentSourceKey Source;
	bool Prepare(std::uint64_t Id, bool bRecord, std::uint64_t Generation = 1, std::uint64_t Connection = 0, std::uint32_t MaxReplyBytes = 4096) noexcept
	{
		if (Connection == 0) { Connection = Id; }
		Source = {Id, Generation, Connection};
		AITransport::FRequestLimits Limits;
		Limits.MaxOutstanding = 128; Limits.RequestQueueSlots = 128; Limits.CancelQueueSlots = 128;
		Limits.TraceRecords = bRecord ? 128 : 0; Limits.MaxRequestBytes = 4096; Limits.MaxReplyBytes = MaxReplyBytes;
		Limits.MaxSnapshotBytes = 65536; Limits.MaxReservedBytes = 8 * 1024 * 1024;
		return Channel.Prepare(Limits, {1, Connection, 0}, {1, Id, Generation}, {1, 999, 1}) == AITransport::ETransportStatus::Success
			&& Channel.OpenRoles(Requests, Replies, Reader, Writer) == AITransport::ETransportStatus::Success
			&& Inputs.Prepare({8, 65536, 1024, 1024 * 1024}) == AITransport::ETransportStatus::Success;
	}
	bool Send(const FStimulusCommandView& Command, std::uint64_t TargetTick = 0, std::uint32_t Schema = StimulusCommandSchema) noexcept
	{
		std::array<std::byte, 4096> Bytes;
		std::array<std::byte, 65536> Snapshot;
		std::size_t P = 0, S = 0;
		if (EncodeStimulusCommand(Command, Bytes, Snapshot, P, S) != ERuntimeStatus::Ready) { return false; }
		AITransport::FSnapshotLease Lease;
		if (S != 0)
		{
			if (S != CachedBytes || !std::equal(Snapshot.begin(), Snapshot.begin() + S, CachedSnapshot.begin()))
			{
				if (Inputs.TryPublish(StimulusCommandSchema, SnapshotRevision, std::span{Snapshot}.first(S)) != AITransport::ETransportStatus::Success) { return false; }
				++SnapshotRevision; std::copy_n(Snapshot.begin(), S, CachedSnapshot.begin()); CachedBytes = S;
			}
			if (Inputs.TryAcquireLatest(Lease) != AITransport::ETransportStatus::Success) { return false; }
		}
		AITransport::FRequestTicket Ticket;
		if (Requests.TryRequest({Sequence, TargetTick, StimulusStageId, Schema, std::span{Bytes}.first(P)}, S == 0 ? nullptr : &Lease, Ticket) != AITransport::ETransportStatus::Success) { return false; }
		++Sequence; return true;
	}
	bool SendRaw(std::span<const std::byte> Bytes) noexcept
	{
		AITransport::FRequestTicket Ticket;
		const auto Status = Requests.TryRequest({Sequence, 0, StimulusStageId, StimulusCommandSchema, Bytes}, nullptr, Ticket);
		if (Status != AITransport::ETransportStatus::Success) { return false; }
		++Sequence; return true;
	}
	bool Receive(FStimulusCommandReply& Out) noexcept
	{
		AITransport::FRequestReply Reply;
		if (Replies.TryReceive(Reply) != AITransport::ETransportStatus::Success
			|| Reply.Completion.Outcome != AITransport::ERequestOutcome::Completed || Reply.Completion.Schema != StimulusReplySchema || Reply.Snapshot.IsValid()) { return false; }
		const auto Payload = Reply.GetPayload();
		std::copy(Payload.begin(), Payload.end(), ReplyBytes.begin());
		return DecodeStimulusReply(std::span{ReplyBytes}.first(Payload.size()), Out) == ERuntimeStatus::Ready;
	}
};
struct FStimulusTestFixture
{
	FStimulusTestFixture() noexcept {}
	RuntimeSupport::TShared<FRuntimeInstance> Runtime = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	FRuntimeOwner Owner;
	std::array<FStimulusTestClient, 4> Clients;
	FRuntimeConfig Config;
	std::array<std::byte, StimulusMaxFrameBytes> Bytes;
	std::array<FAgentSourceKey, 16> SourceStorage;
	std::array<FStimulusFrameEvent, 256> EventStorage;
	std::array<FStimulusFrameAmbient, 256> AmbientStorage;
	FStimulusFrameView Frame;
	FStagePublication Publication;
	std::uint64_t Tick = 0;
	~FStimulusTestFixture() { if (Runtime) { static_cast<void>(Runtime->Stop()); } }
	bool Prepare(FRuntimeStimulusConfig C, bool bRecord = false) noexcept
	{
		Config.Stimulus = C; Config.MaxAgents = 0; Config.MaxStageOutputBytes = C.MaxFrameBytes;
		Config.MaxReservedBytes = 512ULL * 1024 * 1024;
		Config.Admission.MaxStreams = C.MaxSources;
		Config.Admission.MaxPendingPerStream = 128; Config.Admission.IntakePerStream = 128; Config.Admission.StageAdmissionsPerStream = 128;
		Config.Admission.MaxRequestBytes = 4096; Config.Admission.MaxReplyBytes = 4096; Config.Admission.MaxSnapshotBytes = 65536;
		Config.Admission.TraceRecordsPerStream = bRecord ? 128 : 0; Config.Admission.MaxReplayRecords = bRecord ? C.MaxSources * 128 : 0;
		if (!Runtime || C.MaxSources > Clients.size()) { return false; }
		const auto Prepared = Runtime->Prepare(Config);
		if (Prepared != ERuntimeStatus::Ready) { std::fprintf(stderr, "fixture runtime prepare=%u\n", unsigned(Prepared)); return false; }
		if (Runtime->Start(Owner) != ERuntimeStatus::Ready) { return false; }
		for (std::uint32_t Index = 0; Index < C.MaxSources; ++Index)
		{
			if (!Clients[Index].Prepare(10 + Index, bRecord)
				|| Runtime->AttachRequestServer(Owner, std::move(Clients[Index].Reader), std::move(Clients[Index].Writer)) != ERuntimeStatus::Ready) { std::fprintf(stderr, "fixture source prepare/attach=%u\n", Index); return false; }
		}
		return !bRecord || Runtime->BeginPerceptionRecording(Owner) == ERuntimeStatus::Ready;
	}
	bool ReadFrame() noexcept
	{
		return Runtime->CopyStagePublication(Owner, StimulusStageId, Bytes, Publication) == ERuntimeStatus::Ready
			&& DecodeStimulusFrame(std::span{Bytes}.first(Publication.ByteCount), {SourceStorage, EventStorage, AmbientStorage}, Frame) == ERuntimeStatus::Ready;
	}
	bool Advance(std::uint64_t Count = 1) noexcept
	{
		FRuntimeAdvanceResult Result;
		if (Runtime->StepTicks(Owner, Count, Result) != ERuntimeStatus::Ready || Result.StageFailures != 0 || Result.AdmissionFailures != 0) { return false; }
		Tick = Result.EndTick; return ReadFrame();
	}
	bool Call(std::uint32_t Source, const FStimulusCommandView& C, FStimulusCommandReply& Reply) noexcept
	{
		return Clients[Source].Send(C) && Advance() && Clients[Source].Receive(Reply);
	}
};
inline FRuntimeStimulusConfig SmallStimulusConfig() noexcept
{
	FRuntimeStimulusConfig C;
	C.bEnabled = true; C.MaxSources = 2; C.MaxEmittersPerSource = 4;
	C.MaxEventsPerSource = 4; C.MaxPayloadBytesPerSource = 32; C.MaxAmbientKeysPerSource = 4; C.MaxAmbientControlsPerSource = 4;
	C.MaxFrameEvents = 8; C.MaxFramePayloadBytes = 64; C.MaxFrameAmbientControls = 8; C.MaxOutputEvents = 8;
	C.RecentInputs = 8; C.RecentPayloadBytes = 512; C.MaxInputAgeTicks = 4;
	C.MaxFramePins = 4; C.MaxPinsPerSource = 2; C.PinLifetimeTicks = 3; C.MaxFrameBytes = 2048;
	C.CategoryCount = 1; C.Categories[0] = {1, StimulusBus::EStimulusKind::Sound};
	return C;
}
inline FStimulusCommandView Emit(std::uint64_t Sequence = 1, std::uint64_t Tick = 0, std::uint64_t Emitter = 1, std::uint64_t Generation = 1) noexcept
{
	FStimulusCommandView C; C.Kind = EStimulusCommand::Emit; C.Event.Emitter = Emitter;
	C.Event.Generation = Generation; C.Event.Sequence = Sequence; C.Event.EmissionTick = Tick; C.Event.Category = 1;
	C.Event.Position = {1, 2, 3}; return C;
}
}
