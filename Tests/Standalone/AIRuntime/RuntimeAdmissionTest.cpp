#include "AIRuntime/RuntimeInstance.h"
#include "AITransport/EndpointRegistry.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"

#include <array>
#include <barrier>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <thread>

namespace Nexus::AIRuntime::Tests
{
using namespace AITransport;
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #__VA_ARGS__); return false; } } while (false)

struct FStageOutput
{
	std::uint64_t Sum = 0;
	std::uint64_t Count = 0;
	bool operator==(const FStageOutput&) const = default;
};

class FRequestStage final : public IRuntimeStage
{
public:
	explicit FRequestStage(bool bInFailFirst = false, bool bInRetain = false, std::barrier<>* InBarrier = nullptr, bool bInEcho = false, bool bInLimitTest = false) noexcept
		: bFailFirst(bInFailFirst), bRetain(bInRetain), Barrier(InBarrier), bEcho(bInEcho), bLimitTest(bInLimitTest) {}
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
	FStageOutput Output;
	std::array<FRuntimeRequestKey, 64> Seen{};
	std::size_t SeenCount = 0;
	FSnapshotLease Backend;
	bool bLimitPreserved = false;
private:
	void ResetForInstance() noexcept override { Output = {}; SeenCount = 0; Backend.Reset(); }
	ERuntimeStatus Execute(FStageContext& Context) noexcept override
	{
		if (Context.Tick() == 1 && Barrier) { Barrier->arrive_and_wait(); Barrier->arrive_and_wait(); }
		if (Context.Tick() >= 3) { Backend.Reset(); }
		for (const FRuntimeRequestView& Request : Context.Requests())
		{
			if (SeenCount < Seen.size()) { Seen[SeenCount++] = Request.Key; }
			if (bRetain && Request.bHasSnapshot && !Backend.IsValid())
			{
				if (Context.CloneInputSnapshot(Request.Key, Backend) != ETransportStatus::Success) { return ERuntimeStatus::AdmissionFailure; }
			}
			if (bRetain && Context.Tick() < 3) { continue; }
			std::uint64_t Value = Request.Payload.empty() ? 0 : std::to_integer<unsigned>(Request.Payload[0]);
			if (Request.bHasSnapshot && !Request.SnapshotBytes.empty()) { Value += std::to_integer<unsigned>(Request.SnapshotBytes[0]); }
			const std::array<std::byte, 1> Reply{{std::byte(Value & 255)}};
			FSnapshotLease Response;
			if (bEcho && Request.bHasSnapshot && Context.CloneInputSnapshot(Request.Key, Response) != ETransportStatus::Success) { return ERuntimeStatus::AdmissionFailure; }
			if (bLimitTest && Context.Tick() == 1)
			{
				const std::array<std::byte, 9> Oversized{};
				bLimitPreserved = Context.CompleteRequest(Request.Key, 7, Oversized, std::move(Response)) == ERuntimeStatus::CapacityExceeded && Response.IsValid();
				if (!bLimitPreserved) { return ERuntimeStatus::AdmissionFailure; }
			}
			if (Context.CompleteRequest(Request.Key, 7, Reply, std::move(Response)) != ERuntimeStatus::Ready) { return ERuntimeStatus::AdmissionFailure; }
			Output.Sum += Value;
			++Output.Count;
		}
		if (bLimitTest && Context.Tick() == 1) { Output = {}; }
		if (bFailFirst && Context.Tick() == 1) { Output = {}; return ERuntimeStatus::AdmissionFailure; }
		return Context.Publish(std::as_bytes(std::span{&Output, 1}));
	}
	bool bFailFirst;
	bool bRetain;
	std::barrier<>* Barrier;
	bool bEcho;
	bool bLimitTest;
};

FRuntimeConfig Config(bool bTrace = true, bool bReplay = false) noexcept
{
	FRuntimeConfig Result;
	Result.MaxAgents = 0;
	Result.MaxStages = 1;
	Result.MaxStageDependencies = 0;
	Result.MaxStageOutputBytes = sizeof(FStageOutput);
	Result.StageBudget = 1;
	Result.Admission.MaxStreams = 2;
	Result.Admission.MaxPendingPerStream = 8;
	Result.Admission.IntakePerStream = 8;
	Result.Admission.StageAdmissionsPerStream = 1;
	Result.Admission.MaxRequestBytes = 8;
	Result.Admission.MaxReplyBytes = 8;
	Result.Admission.MaxSnapshotBytes = 128;
	Result.Admission.TraceRecordsPerStream = bTrace ? 16 : 0;
	Result.Admission.MaxReplayRecords = bReplay ? 16 : 0;
	return Result;
}

struct FSource
{
	FRequestChannel Channel;
	FRequestProducer Producer;
	FReplyConsumer Replies;
	FRequestReader Reader;
	FReplyWriter Writer;
	bool Prepare(const FRuntimeConfig& Runtime, std::uint64_t Id = 20, std::uint64_t Generation = 1, std::uint32_t Trace = 0, std::uint64_t Connection = 0) noexcept
	{
		FRequestLimits Limits;
		Limits.MaxOutstanding = 8;
		Limits.RequestQueueSlots = 8;
		Limits.CancelQueueSlots = 8;
		Limits.TraceRecords = Trace == 0 ? Runtime.Admission.TraceRecordsPerStream : Trace;
		if (Limits.TraceRecords != 0 && Limits.TraceRecords < Limits.MaxOutstanding) { Limits.MaxOutstanding = Limits.TraceRecords; }
		Limits.MaxRequestBytes = Runtime.Admission.MaxRequestBytes;
		Limits.MaxReplyBytes = Runtime.Admission.MaxReplyBytes;
		Limits.MaxSnapshotBytes = Runtime.Admission.MaxSnapshotBytes;
		Limits.InputSnapshotClones = Runtime.Admission.MaxSnapshotClonesPerRequest;
		return Channel.Prepare(Limits, {9, Connection == 0 ? Generation : Connection, static_cast<std::uint32_t>(Id)}, {9, Id, Generation}, {9, 99, 1}) == ETransportStatus::Success
			&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == ETransportStatus::Success;
	}
	ETransportStatus Send(std::uint64_t Sequence, std::uint64_t Tick, std::byte Value, FRequestTicket& Out,
		std::uint64_t Route = 10, const FSnapshotLease* Snapshot = nullptr) noexcept
	{
		return Producer.TryRequest({Sequence, Tick, Route, 5, std::span{&Value, 1}}, Snapshot, Out);
	}
};

struct FFixture
{
	FRuntimeInstance Runtime;
	FRuntimeOwner Owner;
	RuntimeSupport::TShared<FRequestStage> Stage;
	bool Prepare(const FRuntimeConfig& Settings, bool bFail = false, bool bRetain = false, std::barrier<>* Barrier = nullptr, bool bEcho = false, bool bLimitTest = false) noexcept
	{
		Stage = RuntimeSupport::TryMakeShared<FRequestStage>(bFail, bRetain, Barrier, bEcho, bLimitTest);
		const FStageRegistration Registration{{10, 4, 1, 1, 0, EStageWorkClass::Normal}, Stage};
		return Stage && Runtime.Prepare(Settings, std::span{&Registration, 1}) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready;
	}
	bool Attach(FSource& Source) noexcept { return Runtime.AttachRequestServer(Owner, std::move(Source.Reader), std::move(Source.Writer)) == ERuntimeStatus::Ready; }
	bool Step(std::uint64_t Count = 1, FRuntimeAdvanceResult* Out = nullptr) noexcept
	{
		FRuntimeAdvanceResult Result;
		const bool bReady = Runtime.StepTicks(Owner, Count, Result) == ERuntimeStatus::Ready;
		if (Out) { *Out = Result; }
		return bReady && Result.AdmissionFailures == 0;
	}
};

struct FRecorded
{
	FAdmissionTraceRecord Record;
	std::array<std::byte, 8192> Request{}, Input{}, Reply{}, Output{};
	FAdmissionTraceBuffers Buffers() noexcept { return {Request, Input, Reply, Output}; }
	FAdmissionReplayRecord Replay() const noexcept
	{
		return {Record, std::span{Request}.first(Record.RequestBytes), std::span{Input}.first(Record.InputSnapshotBytes),
			std::span{Reply}.first(Record.ReplyBytes), std::span{Output}.first(Record.ReplySnapshotBytes)};
	}
};

bool Scheduling() noexcept
{
	const FRuntimeConfig Settings = Config();
	FFixture F;
	FSource A, B;
	REQUIRE(F.Prepare(Settings) && A.Prepare(Settings, 20) && B.Prepare(Settings, 10) && F.Attach(A) && F.Attach(B));
	FRequestTicket Ticket;
	REQUIRE(A.Send(1, 3, std::byte{10}, Ticket) == ETransportStatus::Success);
	REQUIRE(A.Send(2, 0, std::byte{20}, Ticket) == ETransportStatus::Success);
	REQUIRE(B.Send(1, 0, std::byte{3}, Ticket) == ETransportStatus::Success);
	REQUIRE(F.Step());
	REQUIRE(F.Stage->SeenCount == 2 && F.Stage->Seen[0] == FRuntimeRequestKey{10, 1, 1, 1} && F.Stage->Seen[1] == FRuntimeRequestKey{20, 1, 2, 1});
	FRequestReply Reply;
	REQUIRE(A.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Metadata.Sequence == 2 && Reply.Completion.IntakeTick == 1);
	REQUIRE(B.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Metadata.Sequence == 1);
	REQUIRE(F.Step(2) && A.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Metadata.Sequence == 1 && Reply.Completion.CompletionTick == 3);
	REQUIRE(F.Stage->Output == FStageOutput{33, 3});
	return true;
}

bool Rejections() noexcept
{
	FFixture F;
	FSource A;
	REQUIRE(F.Prepare(Config()) && A.Prepare(Config()) && F.Attach(A) && F.Step());
	FRequestTicket Ticket;
	REQUIRE(A.Send(10, 1, std::byte{1}, Ticket) == ETransportStatus::Success);
	REQUIRE(A.Send(10, 0, std::byte{2}, Ticket) == ETransportStatus::Success);
	REQUIRE(A.Send(11, 2048, std::byte{3}, Ticket) == ETransportStatus::Success);
	REQUIRE(A.Send(12, 0, std::byte{4}, Ticket, 0) == ETransportStatus::Success);
	REQUIRE(A.Send(13, 0, std::byte{5}, Ticket) == ETransportStatus::Success && A.Producer.TryCancel(Ticket) == ETransportStatus::Success);
	REQUIRE(A.Send(14, 0, std::byte{6}, Ticket) == ETransportStatus::Success && F.Step());
	const std::array<ERequestOutcome, 6> Expected{{ERequestOutcome::RejectedLate, ERequestOutcome::RejectedSequence,
		ERequestOutcome::RejectedFuture, ERequestOutcome::UnknownRoute, ERequestOutcome::Cancelled, ERequestOutcome::Completed}};
	for (std::size_t Index = 0; Index < Expected.size(); ++Index)
	{
		FRequestReply Reply;
		FRecorded Trace;
		REQUIRE(A.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Completion.Outcome == Expected[Index] && Reply.Completion.Schema != 0);
		REQUIRE(F.Runtime.TryExtractAdmissionTrace(F.Owner, 20, Trace.Buffers(), Trace.Record) == ERuntimeStatus::Ready);
		REQUIRE(Trace.Record.Outcome == Expected[Index] && Trace.Record.TerminalOrdinal == Index + 1 && Trace.Record.IntakeOrdinal == Index + 1);
	}
	FRequestReply Reply;
	REQUIRE(A.Replies.TryReceive(Reply) == ETransportStatus::Empty);
	return true;
}

bool FailureAndFairness() noexcept
{
	FRuntimeConfig Settings = Config();
	Settings.Admission.IntakePerStream = 1;
	FFixture F;
	FSource Flood, Healthy;
	REQUIRE(F.Prepare(Settings, true) && Flood.Prepare(Settings) && Healthy.Prepare(Settings, 10) && F.Attach(Flood) && F.Attach(Healthy));
	FRequestTicket Ticket;
	for (std::uint64_t Sequence = 1; Sequence <= 6; ++Sequence) { REQUIRE(Flood.Send(Sequence, 0, std::byte{2}, Ticket) == ETransportStatus::Success); }
	REQUIRE(Healthy.Send(1, 0, std::byte{7}, Ticket) == ETransportStatus::Success);
	FRuntimeAdvanceResult Result;
	REQUIRE(F.Step(1, &Result) && Result.StageFailures == 1);
	FRequestReply Reply;
	REQUIRE(Healthy.Replies.TryReceive(Reply) == ETransportStatus::Empty);
	REQUIRE(F.Step() && Healthy.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Completion.IntakeTick == 1
		&& Reply.Completion.StageAdmissionTick == 1 && Reply.Completion.CompletionTick == 2);
	REQUIRE(F.Stage->Output == FStageOutput{9, 2});
	return true;
}

bool TraceCredits() noexcept
{
	const FRuntimeConfig Settings = Config();
	FFixture F;
	FSource A;
	REQUIRE(F.Prepare(Settings) && A.Prepare(Settings, 20, 1, 2) && F.Attach(A));
	FRequestTicket Ticket;
	REQUIRE(A.Send(1, 0, std::byte{1}, Ticket) == ETransportStatus::Success && A.Send(2, 0, std::byte{2}, Ticket) == ETransportStatus::Success);
	REQUIRE(A.Send(3, 0, std::byte{3}, Ticket) == ETransportStatus::RequestCapacity && F.Step(2));
	FRequestReply Reply;
	REQUIRE(A.Replies.TryReceive(Reply) == ETransportStatus::Success && A.Replies.TryReceive(Reply) == ETransportStatus::Success);
	REQUIRE(A.Send(3, 0, std::byte{3}, Ticket) == ETransportStatus::RecordingFull);
	FRecorded Trace;
	Trace.Record.Schema = 999;
	Trace.Request[0] = std::byte{99};
	REQUIRE(F.Runtime.TryExtractAdmissionTrace(F.Owner, 20, {}, Trace.Record) == ERuntimeStatus::CapacityExceeded && Trace.Record.Schema == 999 && Trace.Request[0] == std::byte{99});
	REQUIRE(F.Runtime.TryExtractAdmissionTrace(F.Owner, 20, Trace.Buffers(), Trace.Record) == ERuntimeStatus::Ready && Trace.Record.Key.Sequence == 1);
	REQUIRE(A.Send(3, 0, std::byte{3}, Ticket) == ETransportStatus::Success && F.Step());
	return true;
}

bool SnapshotStop() noexcept
{
	FFixture F;
	FSource A;
	const FRuntimeConfig Settings = Config();
	REQUIRE(F.Prepare(Settings) && A.Prepare(Settings) && F.Attach(A));
	FSnapshotStore Store;
	FSnapshotConfig Limits;
	Limits.Slots = 2; Limits.MaxBytes = 128; Limits.MaxLeases = 4;
	std::array<std::byte, 128> Profile;
	Profile.fill(std::byte{9});
	FSnapshotLease Lease, Rejected;
	REQUIRE(Store.Prepare(Limits) == ETransportStatus::Success && Store.TryPublish(31, 90, Profile) == ETransportStatus::Success
		&& Store.TryAcquireLatest(Lease) == ETransportStatus::Success);
	FRequestTicket Ticket;
	REQUIRE(A.Send(1, 0, std::byte{3}, Ticket, 10, &Lease) == ETransportStatus::Success);
	REQUIRE(Lease.TryClone(Rejected) == ETransportStatus::LeaseLimit);
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(F.Runtime.Stop() == ERuntimeStatus::Ready && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	FRecorded Trace;
	FRequestReply Reply;
	REQUIRE(A.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Completion.Outcome == ERequestOutcome::Stopped);
	REQUIRE(F.Runtime.TryExtractAdmissionTrace(F.Owner, 20, Trace.Buffers(), Trace.Record) == ERuntimeStatus::Ready
		&& Trace.Record.Outcome == ERequestOutcome::Stopped && Trace.Record.IntakeTick == 0 && Trace.Record.InputSnapshotRevision == 90 && std::equal(Profile.begin(), Profile.end(), Trace.Input.begin()));
	REQUIRE(F.Runtime.ValidateOwner(F.Owner) == ERuntimeStatus::StaleOwner);
	Lease.Reset();
	Store.Close();
	REQUIRE(!Store.HasExternalReferences());
	FRuntimeConfig ReplaySettings = Settings;
	ReplaySettings.Admission.MaxReplayRecords = 1;
	FFixture Playback;
	FAdmissionControlRecord Stop;
	REQUIRE(F.Runtime.TryExtractAdmissionControl(F.Owner, Stop) == ERuntimeStatus::Ready);
	const FAdmissionReplayRecord Input = Trace.Replay();
	REQUIRE(Playback.Prepare(ReplaySettings) && Playback.Runtime.PrepareAdmissionReplay(Playback.Owner, std::span{&Input, 1}, std::span{&Stop, 1}) == ERuntimeStatus::Ready);
	FRuntimeObservation Observation;
	REQUIRE(Playback.Runtime.TryObserve(Observation) == ERuntimeStatus::Ready && Observation.Lifecycle == ERuntimeLifecycle::Stopped && Observation.Admission.ReplayMismatches == 0);
	return true;
}

bool BackendCancellation() noexcept
{
	FFixture F;
	FSource A;
	REQUIRE(F.Prepare(Config(), false, true) && A.Prepare(Config()) && F.Attach(A));
	FSnapshotStore Store;
	FSnapshotConfig Limits; Limits.Slots = 2; Limits.MaxBytes = 16;
	FSnapshotLease Lease;
	const std::array<std::byte, 1> Bytes{{std::byte{9}}};
	REQUIRE(Store.Prepare(Limits) == ETransportStatus::Success && Store.TryPublish(3, 1, Bytes) == ETransportStatus::Success && Store.TryAcquireLatest(Lease) == ETransportStatus::Success);
	FRequestTicket Ticket;
	REQUIRE(A.Send(1, 0, std::byte{1}, Ticket, 10, &Lease) == ETransportStatus::Success && F.Step() && F.Stage->Backend.IsValid());
	Lease.Reset();
	Store.Close();
	REQUIRE(A.Producer.TryCancel(Ticket) == ETransportStatus::Success && F.Step() && F.Stage->Backend.IsValid() && Store.HasExternalReferences());
	FRequestReply Reply;
	REQUIRE(A.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Completion.Outcome == ERequestOutcome::Cancelled && F.Step());
	REQUIRE(!F.Stage->Backend.IsValid() && !Store.HasExternalReferences());
	return true;
}

bool CutoffAndAllocations(bool bReady = false) noexcept
{
	REQUIRE(AITransport::Tests::AllocationProbe::Calibrate());
	std::barrier Barrier(2);
	FFixture F;
	FSource A;
	REQUIRE(F.Prepare(Config(), false, false, &Barrier) && A.Prepare(Config()) && F.Attach(A));
	FRequestTicket Old;
	REQUIRE(A.Send(1, bReady ? 0 : 8, std::byte{1}, Old) == ETransportStatus::Success);
	bool bProducer = false, bOwner = false;
	std::size_t ProducerAllocations = 99, OwnerAllocations = 99;
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	std::thread Producer([&]
	{
		Barrier.arrive_and_wait();
		AITransport::Tests::AllocationProbe::Begin();
		FRequestTicket New;
		bProducer = A.Send(2, 0, std::byte{4}, New) == ETransportStatus::Success && A.Producer.TryCancel(Old) == ETransportStatus::Success;
		ProducerAllocations = AITransport::Tests::AllocationProbe::End();
		Barrier.arrive_and_wait();
	});
	std::thread Owner([&]
	{
		AITransport::Tests::AllocationProbe::Begin();
		bOwner = F.Step();
		OwnerAllocations = AITransport::Tests::AllocationProbe::End();
	});
	Owner.join(); Producer.join();
	REQUIRE(bProducer && bOwner && ProducerAllocations == 0 && OwnerAllocations == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	FRequestReply Reply;
	if (bReady)
	{
		REQUIRE(A.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Metadata.Sequence == 1 && Reply.Completion.Outcome == ERequestOutcome::Completed && Reply.Completion.CompletionTick == 1);
		REQUIRE(F.Step());
	}
	else
	{
		REQUIRE(A.Replies.TryReceive(Reply) == ETransportStatus::Empty && F.Stage->SeenCount == 0 && F.Step());
		REQUIRE(A.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Metadata.Sequence == 1 && Reply.Completion.Outcome == ERequestOutcome::Cancelled);
	}
	REQUIRE(A.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Metadata.Sequence == 2 && Reply.Completion.IntakeTick == 2 && Reply.Completion.Outcome == ERequestOutcome::Completed);
	return true;
}

bool FullRepliesAndReconnect() noexcept
{
	FRuntimeConfig Settings = Config(false);
	Settings.Admission.StageAdmissionsPerStream = 8;
	FFixture F;
	REQUIRE(F.Prepare(Settings));
	for (std::uint64_t Generation = 1; Generation <= 5; ++Generation)
	{
		FSource A;
		REQUIRE(A.Prepare(Settings, 20, Generation) && F.Attach(A));
		FRequestTicket Old;
		for (std::uint64_t Sequence = 1; Sequence <= 8; ++Sequence)
		{
			REQUIRE(A.Send(Sequence, Sequence == 8 ? 900 : 0, std::byte{1}, Old) == ETransportStatus::Success);
		}
		REQUIRE(F.Step() && (Generation == 5 ? F.Runtime.Stop() : F.Runtime.DetachRequestServer(F.Owner, 20)) == ERuntimeStatus::Ready);
		for (std::uint64_t Sequence = 1; Sequence <= 8; ++Sequence)
		{
			FRequestReply Reply;
			REQUIRE(A.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Metadata.Sequence == Sequence
				&& Reply.Completion.Outcome == (Sequence == 8 ? (Generation == 5 ? ERequestOutcome::Stopped : ERequestOutcome::Disconnected) : ERequestOutcome::Completed));
		}
		REQUIRE(A.Producer.TryCancel(Old) == ETransportStatus::StaleTicket);
	}
	return true;
}

bool Replay(bool bMutation = false) noexcept
{
	FRuntimeConfig Settings = Config(true, true);
	Settings.Admission.StageAdmissionsPerStream = 8;
	FFixture Live;
	FSource A;
	REQUIRE(Live.Prepare(Settings) && A.Prepare(Settings) && Live.Attach(A));
	FRequestTicket Ticket;
	REQUIRE(A.Send(100, 3, std::byte{10}, Ticket) == ETransportStatus::Success);
	REQUIRE(A.Send(100, 0, std::byte{20}, Ticket) == ETransportStatus::Success);
	REQUIRE(A.Send(99, 0, std::byte{30}, Ticket) == ETransportStatus::Success);
	REQUIRE(A.Send(101, 0, std::byte{40}, Ticket, 0) == ETransportStatus::Success);
	REQUIRE(A.Send(102, 0, std::byte{5}, Ticket) == ETransportStatus::Success);
	REQUIRE(Live.Runtime.SetStageBudget(Live.Owner, 0) == ERuntimeStatus::Ready && Live.Step());
	REQUIRE(Live.Runtime.SetStageBudget(Live.Owner, 1) == ERuntimeStatus::Ready && Live.Runtime.WakeStage(Live.Owner, 10) == ERuntimeStatus::Ready && Live.Step());
	REQUIRE(Live.Runtime.DetachRequestServer(Live.Owner, 20) == ERuntimeStatus::Ready);
	REQUIRE(Live.Runtime.Stop() == ERuntimeStatus::Ready);
	std::array<FRecorded, 5> Trace;
	std::array<FAdmissionReplayRecord, 5> Inputs;
	for (std::size_t Index = 0; Index < Trace.size(); ++Index)
	{
		REQUIRE(Live.Runtime.TryExtractAdmissionTrace(Live.Owner, 20, Trace[Index].Buffers(), Trace[Index].Record) == ERuntimeStatus::Ready);
		Inputs[Index] = Trace[Index].Replay();
	}
	REQUIRE(Trace[0].Record.IntakeOrdinal == 2 && Trace[4].Record.IntakeOrdinal == 1);
	std::array<FAdmissionControlRecord, 8> Controls;
	std::size_t Count = 0;
	while (Count < Controls.size() && Live.Runtime.TryExtractAdmissionControl(Live.Owner, Controls[Count]) == ERuntimeStatus::Ready) { ++Count; }
	REQUIRE(Count == 5);
	if (bMutation) { Trace[3].Reply[0] ^= std::byte{1}; }
	FFixture Playback;
	REQUIRE(Playback.Prepare(Settings) && Playback.Runtime.PrepareAdmissionReplay(Playback.Owner, Inputs, std::span{Controls}.first(Count)) == ERuntimeStatus::Ready);
	FRuntimeAdvanceResult Result;
	REQUIRE(Playback.Runtime.StepTicks(Playback.Owner, 3, Result) == ERuntimeStatus::InvalidReplay);
	REQUIRE(Playback.Runtime.StepTicks(Playback.Owner, 2, Result) == ERuntimeStatus::Ready);
	FRuntimeObservation Observation;
	REQUIRE(Playback.Runtime.TryObserve(Observation) == ERuntimeStatus::Ready && Observation.Lifecycle == ERuntimeLifecycle::Stopped);
	REQUIRE(bMutation ? Observation.Admission.ReplayMismatches > 0 : Observation.Admission.ReplayMismatches == 0);
	REQUIRE(Playback.Stage->Output == Live.Stage->Output);
	return true;
}

bool SnapshotReplay() noexcept
{
	FRuntimeConfig Settings = Config(true, true);
	Settings.Admission.MaxSnapshotBytes = 8192;
	FFixture Live;
	FSource A;
	REQUIRE(Live.Prepare(Settings, false, false, nullptr, true) && A.Prepare(Settings) && Live.Attach(A));
	FSnapshotStore Store;
	FSnapshotConfig Limits; Limits.MaxBytes = 8192; Limits.MaxLeases = 8;
	std::array<std::byte, 5120> Profile; Profile.fill(std::byte{11});
	FSnapshotLease Lease;
	REQUIRE(Store.Prepare(Limits) == ETransportStatus::Success && Store.TryPublish(81, 900, Profile) == ETransportStatus::Success && Store.TryAcquireLatest(Lease) == ETransportStatus::Success);
	FRequestTicket Ticket;
	REQUIRE(A.Send(1, 0, std::byte{4}, Ticket, 10, &Lease) == ETransportStatus::Success);
	std::array<FSnapshotLease, 4> External;
	for (FSnapshotLease& Extra : External) { REQUIRE(Lease.TryClone(Extra) == ETransportStatus::Success); }
	FSnapshotLease Full;
	REQUIRE(Lease.TryClone(Full) == ETransportStatus::LeaseLimit && Live.Step());
	FRequestReply Reply;
	REQUIRE(A.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Snapshot.IsValid() && Reply.Snapshot.GetKey().Revision == 900 && Reply.Snapshot.GetBytes().size() == Profile.size());
	FRecorded Trace;
	REQUIRE(Live.Runtime.TryExtractAdmissionTrace(Live.Owner, 20, Trace.Buffers(), Trace.Record) == ERuntimeStatus::Ready
		&& Trace.Record.CloneBudget == 2 && Trace.Record.InputSnapshotBytes == 5120 && Trace.Record.ReplySnapshotBytes == 5120);
	Reply = {}; Lease.Reset();
	for (FSnapshotLease& Extra : External) { Extra.Reset(); }
	Store.Close();
	REQUIRE(!Store.HasExternalReferences());
	const FAdmissionReplayRecord Input = Trace.Replay();
	FFixture Playback;
	REQUIRE(Playback.Prepare(Settings, false, false, nullptr, true) && Playback.Runtime.PrepareAdmissionReplay(Playback.Owner, std::span{&Input, 1}) == ERuntimeStatus::Ready && Playback.Step());
	REQUIRE(Playback.Stage->Output == Live.Stage->Output);
	Trace.Input[0] ^= std::byte{1};
	FFixture Mutated;
	REQUIRE(Mutated.Prepare(Settings, false, false, nullptr, true) && Mutated.Runtime.PrepareAdmissionReplay(Mutated.Owner, std::span{&Input, 1}) == ERuntimeStatus::Ready);
	FRuntimeAdvanceResult Result;
	REQUIRE(Mutated.Runtime.StepTicks(Mutated.Owner, 1, Result) == ERuntimeStatus::Ready && Result.AdmissionFailures > 0);
	Trace.Input[0] ^= std::byte{1};
	++Trace.Record.InputSnapshotRevision;
	const FAdmissionReplayRecord ChangedRevision = Trace.Replay();
	FFixture Revision;
	REQUIRE(Revision.Prepare(Settings, false, false, nullptr, true) && Revision.Runtime.PrepareAdmissionReplay(Revision.Owner, std::span{&ChangedRevision, 1}) == ERuntimeStatus::Ready);
	REQUIRE(Revision.Runtime.StepTicks(Revision.Owner, 1, Result) == ERuntimeStatus::Ready && Result.AdmissionFailures > 0);
	return true;
}

bool ReplayReconnect() noexcept
{
	FRuntimeConfig Settings = Config(true, true);
	Settings.Admission.MaxStreams = 1;
	Settings.Admission.MaxBudgetControls = 0;
	FFixture Live; REQUIRE(Live.Prepare(Settings));
	std::array<FRecorded, 3> Trace;
	std::array<FAdmissionReplayRecord, 3> Inputs;
	std::array<FAdmissionControlRecord, 4> Controls;
	for (std::size_t Index = 0; Index < 3; ++Index)
	{
		FSource A; REQUIRE(A.Prepare(Settings, 20, Index + 1) && Live.Attach(A));
		FRequestTicket Ticket; REQUIRE(A.Send(1, 0, std::byte(Index + 1), Ticket) == ETransportStatus::Success && Live.Step());
		REQUIRE(Live.Runtime.DetachRequestServer(Live.Owner, 20) == ERuntimeStatus::Ready);
		REQUIRE(Live.Runtime.TryExtractAdmissionTrace(Live.Owner, 20, Trace[Index].Buffers(), Trace[Index].Record) == ERuntimeStatus::Ready);
		REQUIRE(Live.Runtime.TryExtractAdmissionControl(Live.Owner, Controls[Index]) == ERuntimeStatus::Ready);
		Inputs[Index] = Trace[Index].Replay();
	}
	REQUIRE(Live.Runtime.Stop() == ERuntimeStatus::Ready && Live.Runtime.TryExtractAdmissionControl(Live.Owner, Controls[3]) == ERuntimeStatus::Ready);
	FFixture Playback;
	REQUIRE(Playback.Prepare(Settings) && Playback.Runtime.PrepareAdmissionReplay(Playback.Owner, Inputs, Controls) == ERuntimeStatus::Ready);
	FRuntimeAdvanceResult Result;
	REQUIRE(Playback.Runtime.StepTicks(Playback.Owner, 3, Result) == ERuntimeStatus::Ready && Result.AdmissionFailures == 0 && Playback.Stage->Output == Live.Stage->Output);
	return true;
}

bool SameEndpointReconnect() noexcept
{
	FRuntimeConfig Settings = Config(true, true);
	Settings.Admission.MaxStreams = 1;
	FFixture Live; REQUIRE(Live.Prepare(Settings));
	FEndpointRegistry Registry;
	FEndpointRegistryConfig Limits;
	Limits.MaxEndpoints = 2; Limits.MaxActivePairs = 1; Limits.PairStorageSlots = 1;
	Limits.bEnableRequests = true;
	Limits.Requests.MaxOutstanding = 8; Limits.Requests.RequestQueueSlots = 8; Limits.Requests.CancelQueueSlots = 8;
	Limits.Requests.TraceRecords = 16; Limits.Requests.MaxRequestBytes = 8; Limits.Requests.MaxReplyBytes = 8; Limits.Requests.MaxSnapshotBytes = 128;
	REQUIRE(Registry.Prepare(Limits) == ETransportStatus::Success);
	FEndpointHandle A, B;
	REQUIRE(Registry.RegisterEndpoint(20, A) == ETransportStatus::Success && Registry.RegisterEndpoint(99, B) == ETransportStatus::Success);
	std::array<FRecorded, 2> Trace;
	std::array<FAdmissionReplayRecord, 2> Inputs;
	std::array<FAdmissionControlRecord, 2> Controls;
	for (std::size_t Index = 0; Index < 2; ++Index)
	{
		FPairHandle Pair;
		FDuplexPort PortA, PortB;
		REQUIRE(Registry.Connect(A, B, Pair, PortA, PortB) == ETransportStatus::Success);
		FRequestProducer Producer; FReplyConsumer Replies; FRequestReader Reader; FReplyWriter Writer;
		REQUIRE(Registry.OpenRequestRoles(Pair, A, Producer, Replies, Reader, Writer) == ETransportStatus::Success
			&& Live.Runtime.AttachRequestServer(Live.Owner, std::move(Reader), std::move(Writer)) == ERuntimeStatus::Ready);
		const std::array<std::byte, 1> Payload{{std::byte(Index + 3)}};
		FRequestTicket Ticket;
		REQUIRE(Producer.TryRequest({1, 0, 10, 5, Payload}, nullptr, Ticket) == ETransportStatus::Success);
		if (Index == 0) { REQUIRE(Live.Step() && Live.Runtime.DetachRequestServer(Live.Owner, 20) == ERuntimeStatus::Ready); }
		else { REQUIRE(Live.Runtime.Stop() == ERuntimeStatus::Ready); }
		REQUIRE(Live.Runtime.TryExtractAdmissionTrace(Live.Owner, 20, Trace[Index].Buffers(), Trace[Index].Record) == ERuntimeStatus::Ready
			&& Live.Runtime.TryExtractAdmissionControl(Live.Owner, Controls[Index]) == ERuntimeStatus::Ready);
		Inputs[Index] = Trace[Index].Replay();
		FRequestReply Reply;
		REQUIRE(Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Completion.Outcome == (Index == 0 ? ERequestOutcome::Completed : ERequestOutcome::Stopped));
		REQUIRE(Registry.DisconnectPair(Pair) == ETransportStatus::Success);
		Producer = {}; Replies = {}; PortA = {}; PortB = {};
		REQUIRE(Registry.ReclaimRetired() == 1);
	}
	REQUIRE(Trace[0].Record.Key.Generation == Trace[1].Record.Key.Generation && Trace[0].Record.Key.Connection != Trace[1].Record.Key.Connection);
	REQUIRE(Trace[1].Record.IntakeBoundary == EAdmissionBoundary::AfterTickStop && Trace[1].Record.IntakeTick == 1);
	FFixture Playback;
	REQUIRE(Playback.Prepare(Settings) && Playback.Runtime.PrepareAdmissionReplay(Playback.Owner, Inputs, Controls) == ERuntimeStatus::Ready);
	FRuntimeAdvanceResult Result;
	REQUIRE(Playback.Runtime.StepTicks(Playback.Owner, 1, Result) == ERuntimeStatus::Ready && Result.AdmissionFailures == 0 && Playback.Stage->Output == Live.Stage->Output);
	return true;
}

bool RetainedReconnectHistory(bool bExtractOldControl) noexcept
{
	const FRuntimeConfig Settings = Config(true, true);
	FFixture Live;
	FSource Old, Fresh;
	REQUIRE(Live.Prepare(Settings) && Old.Prepare(Settings, 20, 1, 0, 1) && Live.Attach(Old));
	FRequestTicket Ticket;
	REQUIRE(Old.Send(1, 0, std::byte{3}, Ticket) == ETransportStatus::Success
		&& Old.Send(2, 900, std::byte{9}, Ticket) == ETransportStatus::Success
		&& Live.Step() && Live.Runtime.DetachRequestServer(Live.Owner, 20) == ERuntimeStatus::Ready);
	std::array<FAdmissionControlRecord, 3> Controls;
	std::size_t ControlCount = 0;
	if (bExtractOldControl)
	{
		REQUIRE(Live.Runtime.TryExtractAdmissionControl(Live.Owner, Controls[ControlCount]) == ERuntimeStatus::Ready);
		++ControlCount;
	}
	// Both old trace entries remain in their reserved stream region while the same endpoints reconnect.
	REQUIRE(Fresh.Prepare(Settings, 20, 1, 0, 2) && Live.Attach(Fresh));
	REQUIRE(Fresh.Send(1, 0, std::byte{4}, Ticket) == ETransportStatus::Success
		&& Fresh.Send(2, 900, std::byte{10}, Ticket) == ETransportStatus::Success);
	if (!bExtractOldControl) { Fresh.Producer.RequestClose(); }
	REQUIRE(Live.Step());
	if (bExtractOldControl) { REQUIRE(Live.Runtime.DetachRequestServer(Live.Owner, 20) == ERuntimeStatus::Ready); }
	REQUIRE(Live.Runtime.Stop() == ERuntimeStatus::Ready);
	while (ControlCount < Controls.size()
		&& Live.Runtime.TryExtractAdmissionControl(Live.Owner, Controls[ControlCount]) == ERuntimeStatus::Ready) { ++ControlCount; }
	REQUIRE(ControlCount == 3 && Controls[0].Source == 20 && Controls[1].Source == 20
		&& Controls[0].Generation == 1 && Controls[1].Generation == 1
		&& Controls[0].Connection == 1 && Controls[1].Connection == 2
		&& Controls[0].Kind == EAdmissionControlKind::AfterTickClose
		&& Controls[1].Kind == (bExtractOldControl ? EAdmissionControlKind::AfterTickClose : EAdmissionControlKind::StreamClose)
		&& Controls[2].Kind == EAdmissionControlKind::Stop && Controls[0].Order < Controls[1].Order && Controls[1].Order < Controls[2].Order);
	std::array<FRecorded, 4> Trace;
	std::array<FAdmissionReplayRecord, 4> Inputs;
	for (std::size_t Index = 0; Index < Trace.size(); ++Index)
	{
		REQUIRE(Live.Runtime.TryExtractAdmissionTrace(Live.Owner, 20, Trace[Index].Buffers(), Trace[Index].Record) == ERuntimeStatus::Ready);
		REQUIRE(Trace[Index].Record.Key.Connection == (Index < 2 ? 1 : 2)
			&& Trace[Index].Record.Key.Generation == 1 && Trace[Index].Record.TerminalOrdinal == Index % 2 + 1);
		Inputs[Index] = Trace[Index].Replay();
	}
	FFixture Playback;
	REQUIRE(Playback.Prepare(Settings) && Playback.Runtime.PrepareAdmissionReplay(Playback.Owner, Inputs, Controls) == ERuntimeStatus::Ready);
	FRuntimeAdvanceResult Result;
	REQUIRE(Playback.Runtime.StepTicks(Playback.Owner, 2, Result) == ERuntimeStatus::Ready
		&& Result.AdmissionFailures == 0 && Playback.Stage->Output == Live.Stage->Output);
	return true;
}

bool EmptyCloseReplay() noexcept
{
	FRuntimeConfig Settings = Config(true, true);
	Settings.Admission.MaxStreams = 1; Settings.Admission.MaxBudgetControls = 0;
	FFixture Live; REQUIRE(Live.Prepare(Settings));
	std::array<FAdmissionControlRecord, 4> Controls;
	for (std::size_t Index = 0; Index < 3; ++Index)
	{
		FSource A; REQUIRE(A.Prepare(Settings, 20, Index + 1) && Live.Attach(A));
		A.Producer.RequestClose();
		REQUIRE(Live.Step() && Live.Runtime.TryExtractAdmissionControl(Live.Owner, Controls[Index]) == ERuntimeStatus::Ready);
	}
	REQUIRE(Live.Runtime.Stop() == ERuntimeStatus::Ready && Live.Runtime.TryExtractAdmissionControl(Live.Owner, Controls[3]) == ERuntimeStatus::Ready);
	FFixture Playback;
	REQUIRE(Playback.Prepare(Settings) && Playback.Runtime.PrepareAdmissionReplay(Playback.Owner, {}, Controls) == ERuntimeStatus::Ready);
	FRuntimeAdvanceResult Result;
	REQUIRE(Playback.Runtime.StepTicks(Playback.Owner, 3, Result) == ERuntimeStatus::Ready && Result.AdmissionFailures == 0 && Playback.Stage->Output == Live.Stage->Output);
	return true;
}

bool IntentLimits() noexcept
{
	FRuntimeConfig Settings = Config(true, true);
	Settings.Admission.MaxReplyBytes = 16;
	FRuntimeConfig SourceSettings = Settings;
	SourceSettings.Admission.MaxReplyBytes = 8;
	FFixture Live; FSource A;
	REQUIRE(Live.Prepare(Settings, false, false, nullptr, true, true) && A.Prepare(SourceSettings) && Live.Attach(A));
	FSnapshotStore Store; FSnapshotConfig Pool; Pool.MaxBytes = 8;
	FSnapshotLease Lease;
	const std::array<std::byte, 1> Data{{std::byte{1}}};
	REQUIRE(Store.Prepare(Pool) == ETransportStatus::Success && Store.TryPublish(3, 5, Data) == ETransportStatus::Success && Store.TryAcquireLatest(Lease) == ETransportStatus::Success);
	FRequestTicket Ticket; REQUIRE(A.Send(1, 0, std::byte{2}, Ticket, 10, &Lease) == ETransportStatus::Success);
	FRuntimeAdvanceResult Result;
	REQUIRE(Live.Step(1, &Result) && Result.StageFailures == 1 && Live.Stage->bLimitPreserved && Result.FirstFailure == ERuntimeStatus::CapacityExceeded);
	FRequestReply Reply;
	REQUIRE(A.Replies.TryReceive(Reply) == ETransportStatus::Empty && Live.Step());
	REQUIRE(A.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Completion.StageAdmissionTick == 1 && Reply.Completion.CompletionTick == 2);
	REQUIRE(A.Replies.TryReceive(Reply) == ETransportStatus::Empty);
	FRecorded Trace;
	REQUIRE(Live.Runtime.TryExtractAdmissionTrace(Live.Owner, 20, Trace.Buffers(), Trace.Record) == ERuntimeStatus::Ready && Trace.Record.ReplyCapacity == 8);
	const FAdmissionReplayRecord Input = Trace.Replay();
	FFixture Playback;
	REQUIRE(Playback.Prepare(Settings, false, false, nullptr, true, true) && Playback.Runtime.PrepareAdmissionReplay(Playback.Owner, std::span{&Input, 1}) == ERuntimeStatus::Ready && Playback.Step(2));
	REQUIRE(Playback.Stage->bLimitPreserved && Playback.Stage->Output == Live.Stage->Output);
	return true;
}

bool BeforeIntakeCancel() noexcept
{
	FRuntimeConfig Settings = Config(true, true);
	Settings.Admission.IntakePerStream = 1;
	FFixture Live; FSource A;
	REQUIRE(Live.Prepare(Settings) && A.Prepare(Settings) && Live.Attach(A));
	FRequestTicket Ticket;
	REQUIRE(A.Send(1, 0, std::byte{1}, Ticket) == ETransportStatus::Success && A.Send(2, 0, std::byte{2}, Ticket) == ETransportStatus::Success && A.Producer.TryCancel(Ticket) == ETransportStatus::Success);
	REQUIRE(Live.Step(2));
	std::array<FRecorded, 2> Trace;
	std::array<FAdmissionReplayRecord, 2> Inputs;
	for (std::size_t Index = 0; Index < 2; ++Index)
	{
		REQUIRE(Live.Runtime.TryExtractAdmissionTrace(Live.Owner, 20, Trace[Index].Buffers(), Trace[Index].Record) == ERuntimeStatus::Ready);
		Inputs[Index] = Trace[Index].Replay();
	}
	REQUIRE(Trace[1].Record.CancelAdmissionTick == 1 && Trace[1].Record.IntakeTick == 2 && Trace[1].Record.Outcome == ERequestOutcome::Cancelled);
	FFixture Playback;
	REQUIRE(Playback.Prepare(Settings) && Playback.Runtime.PrepareAdmissionReplay(Playback.Owner, Inputs) == ERuntimeStatus::Ready && Playback.Step(2));
	REQUIRE(Playback.Stage->Output == Live.Stage->Output);
	return true;
}

bool Configuration() noexcept
{
	FRuntimeInstance Runtime;
	FRuntimeConfig Settings = Config(true, true);
	FRuntimeCapacity Capacity;
	REQUIRE(FRuntimeInstance::Measure(Settings, Capacity) == ERuntimeStatus::Ready);
	Settings.MaxReservedBytes = Capacity.ReservedBytes - 1;
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::CapacityExceeded && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	Settings.MaxReservedBytes = Capacity.ReservedBytes;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready);
	FRuntimeObservation Old, Current;
	REQUIRE(Runtime.TryObserve(Old) == ERuntimeStatus::Ready);
	Settings.Admission.MaxSnapshotClonesPerRequest = 65;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::InvalidConfiguration && Runtime.TryObserve(Current) == ERuntimeStatus::Ready && Current == Old);
	Settings = Config(); Settings.Admission.TraceRecordsPerStream = 4097;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::InvalidConfiguration);
	Settings = Config(); Settings.Admission.MaxStreams = 65;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::InvalidConfiguration);
	FFixture F; REQUIRE(F.Prepare(Config()));
	FSource A; REQUIRE(A.Prepare(Config()));
	FRuntimeOwner Foreign;
	REQUIRE(F.Runtime.AttachRequestServer(Foreign, std::move(A.Reader), std::move(A.Writer)) == ERuntimeStatus::StaleOwner && A.Reader.GetBinding().Flow != 0 && F.Attach(A));
	return true;
}

bool ReplayFailures() noexcept
{
	FRuntimeConfig Settings = Config(false, true);
	FRecorded Record;
	Record.Record.Key = {20, 1, 1, 1}; Record.Record.Route = 10; Record.Record.Schema = 5; Record.Record.ReplySchema = 7;
	Record.Record.IntakeTick = 1; Record.Record.IntakeOrdinal = 1; Record.Record.EffectiveTargetTick = 1;
	Record.Record.StageAdmissionTick = 1; Record.Record.CompletionTick = 1; Record.Record.TerminalOrdinal = 1;
	Record.Record.Outcome = ERequestOutcome::Completed; Record.Record.Boundary = EAdmissionBoundary::AfterStage;
	Record.Record.CloneBudget = 2; Record.Record.ReplyCapacity = 8; Record.Record.SnapshotCapacity = 128;
	Record.Record.bInputSnapshot = true; Record.Record.InputSnapshotSchema = 3; Record.Record.InputSnapshotRevision = 9; Record.Record.InputSnapshotBytes = 1; Record.Input[0] = std::byte{9};
	Record.Record.RequestBytes = 1; Record.Record.ReplyBytes = 1; Record.Request[0] = std::byte{3}; Record.Reply[0] = std::byte{12};
	const FAdmissionReplayRecord Input = Record.Replay();
	std::size_t Allocations = 0;
	{
		FFixture F; REQUIRE(F.Prepare(Settings));
		const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		REQUIRE(F.Runtime.PrepareAdmissionReplay(F.Owner, std::span{&Input, 1}) == ERuntimeStatus::Ready);
		Allocations = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
		REQUIRE(F.Step());
	}
	REQUIRE(Allocations > 5);
	for (std::size_t Index = 0; Index < Allocations; ++Index)
	{
		FFixture F; REQUIRE(F.Prepare(Settings));
		{
			RuntimeSupport::FAllocationFailureScope Failure(Index);
			REQUIRE(F.Runtime.PrepareAdmissionReplay(F.Owner, std::span{&Input, 1}) == ERuntimeStatus::AllocationFailure);
		}
		FRuntimeObservation Observation;
		REQUIRE(F.Runtime.TryObserve(Observation) == ERuntimeStatus::Ready && !Observation.Admission.bReplay && Observation.Clock.Tick == 0);
		FSource A; REQUIRE(A.Prepare(Settings) && F.Attach(A));
		FRequestTicket Ticket; REQUIRE(A.Send(1, 0, std::byte{4}, Ticket) == ETransportStatus::Success && F.Step());
	}
	return true;
}
}

int main(int Argc, char** Argv)
{
	using namespace Nexus::AIRuntime::Tests;
	if (Argc != 2) { return 2; }
	const std::string_view Case = Argv[1];
	const bool bResult = Case == "scheduling" ? Scheduling() : Case == "rejections" ? Rejections()
		: Case == "failure" ? FailureAndFairness() : Case == "credits" ? TraceCredits() : Case == "stop" ? SnapshotStop()
		: Case == "backend" ? BackendCancellation() : Case == "cutoff" ? CutoffAndAllocations()
		: Case == "retainedcontrols" ? RetainedReconnectHistory(false) : Case == "extractedcontrol" ? RetainedReconnectHistory(true)
		: Case == "emptyclose" ? EmptyCloseReplay() : Case == "intentlimits" ? IntentLimits() : Case == "beforecancel" ? BeforeIntakeCancel()
		: Case == "cutoffcompletion" ? CutoffAndAllocations(true) : Case == "sameendpoint" ? SameEndpointReconnect() : Case == "configuration" ? Configuration() : Case == "reconnect" ? FullRepliesAndReconnect()
		: Case == "snapshotreplay" ? SnapshotReplay() : Case == "replayreconnect" ? ReplayReconnect()
		: Case == "replay" ? Replay() : Case == "mutation" ? Replay(true) : Case == "faults" ? ReplayFailures() : false;
	return bResult ? 0 : 1;
}
