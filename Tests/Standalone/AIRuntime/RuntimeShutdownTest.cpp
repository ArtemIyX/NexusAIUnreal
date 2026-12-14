#include "AIRuntime/RuntimeWorker.h"
#include "AITransport/EndpointRegistry.h"
#include "RuntimeStageFixture.h"
#include "RuntimeWorkerPlatform.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/RequestTestHooks.h"
#include "../AITransport/TransportAllocationProbe.h"

#include <atomic>
#include <cstdio>
#include <string_view>
#include <thread>

namespace Nexus::AIRuntime::Tests
{
using namespace AITransport;
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #__VA_ARGS__); return false; } } while (false)
struct FStopLog { std::array<std::uint64_t, 32> Order{}; std::size_t Count = 0; };
struct FSilentWork
{
	FSnapshotLease Lease;
	std::uint64_t Generation = 0;
	std::atomic_uint64_t ResultGeneration{0};
	bool bDetached = false;
};
class FStopStage final : public IRuntimeStage
{
public:
	FStopStage(std::uint64_t InId = 10, ERuntimeStatus InStatus = ERuntimeStatus::Ready, FStopLog* InLog = nullptr,
		RuntimeSupport::TShared<FSilentWork> InWork = {}, FProducerPort&& InProbe = {}) noexcept
		: Id(InId), Status(InStatus), Log(InLog), Work(std::move(InWork)), Probe(std::move(InProbe)) {}
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this) + (Work ? sizeof(FSilentWork) + 16 : 0); }
	std::uint64_t Stops = 0, Generation = 0, Ignored = 0, Accepted = 0;
	ETransportStatus ProbeStatus = ETransportStatus::NotPrepared;
private:
	void ResetForInstance() noexcept override { ++Generation; }
	ERuntimeStatus Execute(FStageContext& Context) noexcept override
	{
		if (Work && Work->ResultGeneration.load() != 0)
		{
			if (Work->ResultGeneration.load() == Generation) { ++Accepted; } else { ++Ignored; }
		}
		for (const FRuntimeRequestView& Request : Context.Requests())
		{
			if (Work && Request.bHasSnapshot && !Work->Lease.IsValid())
			{
				if (Context.CloneInputSnapshot(Request.Key, Work->Lease) != ETransportStatus::Success) { return ERuntimeStatus::AdmissionFailure; }
				Work->Generation = Generation;
			}
			FSnapshotLease Reply;
			if (Request.bHasSnapshot && Context.CloneInputSnapshot(Request.Key, Reply) != ETransportStatus::Success) { return ERuntimeStatus::AdmissionFailure; }
			if (Context.CompleteRequest(Request.Key, 7, Request.Payload, std::move(Reply)) != ERuntimeStatus::Ready) { return ERuntimeStatus::AdmissionFailure; }
		}
		return ERuntimeStatus::Ready;
	}
	ERuntimeStatus StopForInstance() noexcept override
	{
		++Stops; ++Generation;
		if (Log) { Log->Order[Log->Count++] = Id; }
		if (Work) { Work->bDetached = true; }
		ProbeStatus = Probe.TrySend(3, {});
		return Status;
	}
	std::uint64_t Id;
	ERuntimeStatus Status;
	FStopLog* Log;
	RuntimeSupport::TShared<FSilentWork> Work;
	FProducerPort Probe;
};
FRuntimeConfig ShutdownConfig() noexcept
{
	FRuntimeConfig C = StageConfig();
	C.Admission.MaxStreams = 2; C.Admission.MaxPendingPerStream = 4;
	C.Admission.IntakePerStream = 4; C.Admission.StageAdmissionsPerStream = 4;
	C.Admission.TraceRecordsPerStream = 4; C.Admission.MaxReplayRecords = 4;
	C.Admission.MaxRequestBytes = 8; C.Admission.MaxReplyBytes = 8; C.Admission.MaxSnapshotBytes = 16;
	return C;
}
struct FSource
{
	FRequestChannel Channel; FRequestProducer Producer; FReplyConsumer Replies; FRequestReader Reader; FReplyWriter Writer;
	bool Prepare(const FRuntimeConfig& C, std::uint64_t Source = 20, std::uint64_t Generation = 1) noexcept
	{
		FRequestLimits L; L.MaxOutstanding = 4; L.RequestQueueSlots = 4; L.CancelQueueSlots = 4; L.TraceRecords = C.Admission.TraceRecordsPerStream;
		L.MaxRequestBytes = 8; L.MaxReplyBytes = 8; L.MaxSnapshotBytes = 16;
		return Channel.Prepare(L, {1, Generation, 0}, {1, Source, Generation}, {1, 99, 1}) == ETransportStatus::Success
			&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == ETransportStatus::Success;
	}
	ETransportStatus Submit(std::uint64_t Sequence, std::uint64_t Tick, FRequestTicket& Out, const FSnapshotLease* Lease = nullptr) noexcept
	{
		const std::byte Byte{static_cast<unsigned char>(Sequence)};
		return Producer.TryRequest({Sequence, Tick, 10, 5, std::span{&Byte, 1}}, Lease, Out);
	}
};
struct FOwnedPorts
{
	RuntimeSupport::TUnique<FEndpointRegistry> Registry = RuntimeSupport::TryMakeUnique<FEndpointRegistry>();
	FEndpointHandle A, B; FPairHandle Pair; FDuplexPort PortA, PortB;
	FRequestProducer Producer; FReplyConsumer Replies; FRequestReader Reader; FReplyWriter Writer;
	bool Prepare(std::uint64_t Source = 20) noexcept
	{
		FEndpointRegistryConfig C; C.MaxEndpoints = 2; C.MaxActivePairs = 1; C.PairStorageSlots = 1;
		C.Channel.Slots = 2; C.Channel.MaxPayloadBytes = 8;
		C.bEnableSnapshots = true; C.Snapshots.MaxBytes = 16; C.Snapshots.MaxLeases = 32;
		C.bEnableRequests = true; C.Requests.MaxOutstanding = 4; C.Requests.RequestQueueSlots = 4; C.Requests.CancelQueueSlots = 4;
		C.Requests.TraceRecords = 4; C.Requests.MaxRequestBytes = 8; C.Requests.MaxReplyBytes = 8; C.Requests.MaxSnapshotBytes = 16;
		return Registry && Registry->Prepare(C) == ETransportStatus::Success && Registry->RegisterEndpoint(Source, A) == ETransportStatus::Success
			&& Registry->RegisterEndpoint(99, B) == ETransportStatus::Success && Registry->Connect(A, B, Pair, PortA, PortB) == ETransportStatus::Success
			&& Registry->OpenRequestRoles(Pair, A, Producer, Replies, Reader, Writer) == ETransportStatus::Success;
	}
};
struct FFixture
{
	RuntimeSupport::TShared<FRuntimeInstance> Instance = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	FRuntimeOwner Owner;
	bool Prepare(RuntimeSupport::TShared<FStopStage> Stage, FRuntimeConfig C = ShutdownConfig()) noexcept
	{
		const auto R = Registration(10, Stage);
		return Instance && Instance->Prepare(C, std::span{&R, 1}) == ERuntimeStatus::Ready && Instance->Start(Owner) == ERuntimeStatus::Ready;
	}
	bool Attach(FSource& S) noexcept { return Instance->AttachRequestServer(Owner, std::move(S.Reader), std::move(S.Writer)) == ERuntimeStatus::Ready; }
};
bool Hooks() noexcept
{
	FStopLog Log;
	auto A = RuntimeSupport::TryMakeShared<FStopStage>(20, ERuntimeStatus::Busy, &Log);
	auto B = RuntimeSupport::TryMakeShared<FStopStage>(10, ERuntimeStatus::InvalidConfiguration, &Log);
	FRuntimeInstance Instance; FRuntimeOwner Owner;
	const std::array<FStageRegistration, 2> R{{Registration(10, B), Registration(20, A)}};
	const FStageEdge Edge{20, 10};
	REQUIRE(Instance.Prepare(ShutdownConfig(), R, std::span{&Edge, 1}) == ERuntimeStatus::Ready && A->Stops == 0 && B->Stops == 0
		&& Instance.Start(Owner) == ERuntimeStatus::Ready);
	FSource Source; REQUIRE(Source.Prepare(ShutdownConfig()) && Instance.AttachRequestServer(Owner, std::move(Source.Reader), std::move(Source.Writer)) == ERuntimeStatus::Ready);
	FRequestTicket Ticket; REQUIRE(Source.Submit(1, 100, Ticket) == ETransportStatus::Success);
	REQUIRE(Instance.Stop() == ERuntimeStatus::StageShutdownFailure && Instance.Stop() == ERuntimeStatus::StageShutdownFailure);
	FRequestReply Reply; REQUIRE(Source.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Completion.Outcome == ERequestOutcome::Stopped);
	FRuntimeObservation O; FStageObservation S;
	REQUIRE(Instance.TryObserve(O) == ERuntimeStatus::Ready && O.Lifecycle == ERuntimeLifecycle::Stopped
		&& O.Stop.FailureCount == 2 && O.Stop.FirstStageId == 20 && O.Stop.FirstFailure == ERuntimeStatus::Busy
		&& Log.Count == 2 && Log.Order[0] == 20 && Log.Order[1] == 10 && A->Stops == 1 && B->Stops == 1);
	REQUIRE(Instance.ReadStageObservation(Owner, 20, S) == ERuntimeStatus::Ready && S.LastStopStatus == ERuntimeStatus::Busy);
	REQUIRE(Instance.Start(Owner) == ERuntimeStatus::Ready && Instance.ReadStageObservation(Owner, 20, S) == ERuntimeStatus::Ready && S.LastStopStatus == ERuntimeStatus::Ready);
	REQUIRE(Instance.Stop() == ERuntimeStatus::StageShutdownFailure && A->Stops == 2 && B->Stops == 2);
	return true;
}
bool Candidates() noexcept
{
	auto Stage = RuntimeSupport::TryMakeShared<FStopStage>();
	FRuntimeInstance Instance; FRuntimeOwner Owner; const auto R = Registration(10, Stage);
	REQUIRE(Instance.Prepare(ShutdownConfig(), std::span{&R, 1}) == ERuntimeStatus::Ready && Instance.Stop() == ERuntimeStatus::Ready && Stage->Stops == 0);
	REQUIRE(Instance.Start(Owner) == ERuntimeStatus::Ready && Instance.Stop() == ERuntimeStatus::Ready && Stage->Stops == 1);
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Instance.Prepare(ShutdownConfig(), std::span{&R, 1}) == ERuntimeStatus::Ready);
	const auto Allocations = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	for (std::size_t Index = 0; Index < Allocations; ++Index)
	{
		{ RuntimeSupport::FAllocationFailureScope Fail(Index); REQUIRE(Instance.Prepare(ShutdownConfig(), std::span{&R, 1}) == ERuntimeStatus::AllocationFailure); }
		REQUIRE(Stage->Stops == 1);
	}
	REQUIRE(Instance.Start(Owner) == ERuntimeStatus::Ready && Instance.Stop() == ERuntimeStatus::Ready && Stage->Stops == 2);
	return true;
}
bool ReplayHooks() noexcept
{
	const FAdmissionControlRecord Stop{EAdmissionControlKind::Stop, 0, 0, 0, 0, 0, 1};
	FFixture F; auto Stage = RuntimeSupport::TryMakeShared<FStopStage>(10, ERuntimeStatus::Busy);
	REQUIRE(F.Prepare(Stage));
	FAdmissionControlRecord Invalid = Stop; Invalid.Order = 0;
	REQUIRE(F.Instance->PrepareAdmissionReplay(F.Owner, {}, std::span{&Invalid, 1}) == ERuntimeStatus::InvalidReplay && Stage->Stops == 0);
	{
		RuntimeSupport::FAllocationFailureScope Fail(0);
		REQUIRE(F.Instance->PrepareAdmissionReplay(F.Owner, {}, std::span{&Stop, 1}) == ERuntimeStatus::AllocationFailure && Stage->Stops == 0);
	}
	REQUIRE(F.Instance->PrepareAdmissionReplay(F.Owner, {}, std::span{&Stop, 1}) == ERuntimeStatus::Ready && Stage->Stops == 1);
	FRuntimeObservation O; REQUIRE(F.Instance->TryObserve(O) == ERuntimeStatus::Ready && O.Lifecycle == ERuntimeLifecycle::Stopped && O.Stop.FirstFailure == ERuntimeStatus::Busy);
	FRuntimeWorker Worker; REQUIRE(Worker.Start(F.Instance, F.Owner) == ERuntimeWorkerStatus::Ready && Worker.Join() == ERuntimeWorkerStatus::Ready);
	FStageObservation S; FRuntimeWorkerObservation WO;
	REQUIRE(Worker.ReadStageObservation(10, S) == ERuntimeStatus::Ready && S.LastStopStatus == ERuntimeStatus::Busy
		&& Worker.TryObserve(WO) == ERuntimeWorkerStatus::Ready && WO.Runtime.Stop.FailureCount == 1 && Worker.Reset() == ERuntimeWorkerStatus::Ready);
	REQUIRE(Stage->Stops == 1);
	FFixture Later; auto Other = RuntimeSupport::TryMakeShared<FStopStage>(10, ERuntimeStatus::Busy);
	REQUIRE(Later.Prepare(Other));
	FAdmissionControlRecord End = Stop; End.Tick = 1;
	REQUIRE(Later.Instance->PrepareAdmissionReplay(Later.Owner, {}, std::span{&End, 1}) == ERuntimeStatus::Ready);
	FRuntimeAdvanceResult Result;
	REQUIRE(Later.Instance->StepTicks(Later.Owner, 1, Result) == ERuntimeStatus::Ready && Result.EndTick == 1
		&& Result.FirstFailure == ERuntimeStatus::StageShutdownFailure && Result.Stop.FirstFailure == ERuntimeStatus::Busy && Other->Stops == 1);
	return true;
}
bool ManualDestruction() noexcept
{
	FSource Source; auto Stage = RuntimeSupport::TryMakeShared<FStopStage>();
	REQUIRE(Source.Prepare(ShutdownConfig()));
	{
		FFixture F; REQUIRE(F.Prepare(Stage) && F.Attach(Source));
		FRequestTicket Ticket; REQUIRE(Source.Submit(1, 100, Ticket) == ETransportStatus::Success);
		FRuntimeAdvanceResult R; REQUIRE(F.Instance->StepTicks(F.Owner, 1, R) == ERuntimeStatus::Ready);
		REQUIRE(Source.Submit(2, 0, Ticket) == ETransportStatus::Success);
	}
	REQUIRE(Stage->Stops == 1);
	for (std::uint64_t Sequence = 1; Sequence <= 2; ++Sequence)
	{
		FRequestReply Reply; REQUIRE(Source.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Metadata.Sequence == Sequence && Reply.Completion.Outcome == ERequestOutcome::Stopped);
	}
	FRequestReply Reply; REQUIRE(Source.Replies.TryReceive(Reply) == ETransportStatus::Closed);
	return true;
}
bool OwnedAndParked() noexcept
{
	FOwnedPorts P; REQUIRE(P.Prepare());
	const std::array<std::byte, 1> Bytes{{std::byte{9}}};
	FSnapshotLease Input;
	REQUIRE(P.PortA.Send.TryPublishSnapshot(11, 77, Bytes) == ETransportStatus::Success && P.PortA.Send.TryAcquirePublishedSnapshot(Input) == ETransportStatus::Success);
	auto Work = RuntimeSupport::TryMakeShared<FSilentWork>();
	auto Stage = RuntimeSupport::TryMakeShared<FStopStage>(10, ERuntimeStatus::Ready, nullptr, Work, std::move(P.PortA.Send));
	FFixture F; REQUIRE(F.Prepare(Stage) && F.Instance->AttachRequestServer(F.Owner, std::move(P.Reader), std::move(P.Writer)) == ERuntimeStatus::Ready);
	FRequestTicket Ticket;
	REQUIRE(P.Producer.TryRequest({1, 0, 10, 5, Bytes}, &Input, Ticket) == ETransportStatus::Success
		&& P.Producer.TryRequest({2, 100, 10, 5, Bytes}, &Input, Ticket) == ETransportStatus::Success);
	FRuntimeAdvanceResult R; REQUIRE(F.Instance->StepTicks(F.Owner, 1, R) == ERuntimeStatus::Ready && Work->Lease.IsValid());
	REQUIRE(F.Instance->Pause(F.Owner) == ERuntimeStatus::Ready);
	FEndpointRegistryDescription D; REQUIRE(P.Registry->Describe(D) == ETransportStatus::Success);
	FRuntimeObservation Before, After; REQUIRE(F.Instance->TryObserve(Before) == ERuntimeStatus::Ready);
	REQUIRE(F.Instance->AdoptEndpointRegistry(F.Owner, std::move(P.Registry)) == ERuntimeStatus::Ready && !P.Registry
		&& F.Instance->TryObserve(After) == ERuntimeStatus::Ready && After.Capacity.OwnedRegistryBytes == sizeof(FEndpointRegistry) + D.Capacity.ReservedBytes
		&& After.Capacity.ReservedBytes == Before.Capacity.ReservedBytes + After.Capacity.OwnedRegistryBytes);
	REQUIRE(P.PortB.Send.TrySend(3, Bytes) == ETransportStatus::Success && P.PortB.Send.TrySend(3, Bytes) == ETransportStatus::Success);
	FRuntimeWorker Worker; REQUIRE(Worker.Start(F.Instance, F.Owner, {false}) == ERuntimeWorkerStatus::Ready);
	AITransport::Tests::RequestTestHooks::ArmBeforePublish();
	FRequestTicket Unchanged{.Generation = 999}; ETransportStatus Published = ETransportStatus::Empty;
	std::atomic_bool Finished{false};
	std::thread Producer([&]
	{
		Published = P.Producer.TryRequest({3, 0, 10, 5, Bytes}, &Input, Unchanged);
		Finished.store(true);
	});
	while (!AITransport::Tests::RequestTestHooks::BeforePublishReached()) { FWorkerPlatform::Yield(); }
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Worker.RequestStop() == ERuntimeWorkerStatus::Ready && Worker.Join() == ERuntimeWorkerStatus::Ready);
	REQUIRE(!Finished.load() && Stage->Stops == 1 && Work->bDetached && Stage->ProbeStatus == ETransportStatus::Closed
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	AITransport::Tests::RequestTestHooks::ReleaseBeforePublish();
	Producer.join();
	REQUIRE(Published == ETransportStatus::Closed && Unchanged.Generation == 999);
	FRequestReply Reply; FSnapshotLease RetainedReply;
	REQUIRE(P.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Metadata.Sequence == 1 && Reply.Completion.Outcome == ERequestOutcome::Completed);
	RetainedReply = std::move(Reply.Snapshot);
	REQUIRE(P.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Metadata.Sequence == 2 && Reply.Completion.Outcome == ERequestOutcome::Stopped
		&& P.Replies.TryReceive(Reply) == ETransportStatus::Closed);
	FWireMessage Event; REQUIRE(P.PortA.Receive.TryReceive(Event) == ETransportStatus::Success && P.PortA.Receive.TryReceive(Event) == ETransportStatus::Success
		&& P.PortA.Receive.TryReceive(Event) == ETransportStatus::Closed && P.PortB.Send.TrySend(3, Bytes) == ETransportStatus::Closed);
	REQUIRE(Worker.Reset() == ERuntimeWorkerStatus::Ready && F.Instance->Start(F.Owner) == ERuntimeStatus::InvalidTransition);
	REQUIRE(F.Instance->Reset() == ERuntimeStatus::Ready);
	F.Instance.reset(); Stage.reset();
	P.Producer = {}; P.Replies = {}; P.PortA = {}; P.PortB = {};
	REQUIRE(Work->Lease.GetKey().Revision == 77 && Work->Lease.GetBytes()[0] == std::byte{9}
		&& RetainedReply.GetKey().Revision == 77 && RetainedReply.GetBytes()[0] == std::byte{9});
	bool bReleased = false;
	std::thread Release([&, Backend = std::move(Work->Lease), ReplyLease = std::move(RetainedReply), InputLease = std::move(Input)]() mutable
	{
		bReleased = Backend.GetKey().Revision == 77 && ReplyLease.GetBytes()[0] == std::byte{9} && InputLease.GetBytes()[0] == std::byte{9};
		Backend.Reset(); ReplyLease.Reset(); InputLease.Reset();
	});
	Release.join();
	REQUIRE(bReleased);
	return true;
}
bool FullHistoryAndLateWork() noexcept
{
	auto Work = RuntimeSupport::TryMakeShared<FSilentWork>(); auto Stage = RuntimeSupport::TryMakeShared<FStopStage>(10, ERuntimeStatus::Ready, nullptr, Work);
	FFixture F; FSource S; REQUIRE(F.Prepare(Stage) && S.Prepare(ShutdownConfig()) && F.Attach(S));
	FSnapshotStore Store; FSnapshotConfig C; C.MaxBytes = 16;
	const std::array<std::byte, 1> Bytes{{std::byte{5}}}; FSnapshotLease Lease;
	REQUIRE(Store.Prepare(C) == ETransportStatus::Success && Store.TryPublish(7, 90, Bytes) == ETransportStatus::Success && Store.TryAcquireLatest(Lease) == ETransportStatus::Success);
	FRequestTicket T; REQUIRE(S.Submit(1, 0, T, &Lease) == ETransportStatus::Success);
	FRequestTicket Cancelled;
	for (std::uint64_t Seq = 2; Seq <= 4; ++Seq)
	{
		REQUIRE(S.Submit(Seq, Seq >= 3 ? 100 : 0, T) == ETransportStatus::Success);
		if (Seq == 3) { Cancelled = T; }
	}
	FRuntimeAdvanceResult R; REQUIRE(F.Instance->StepTicks(F.Owner, 1, R) == ERuntimeStatus::Ready);
	REQUIRE(S.Producer.TryCancel(Cancelled) == ETransportStatus::Success);
	REQUIRE(AITransport::Tests::AllocationProbe::Calibrate());
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	AITransport::Tests::AllocationProbe::Begin();
	const auto Stopped = F.Instance->Stop();
	const auto Allocations = AITransport::Tests::AllocationProbe::End();
	REQUIRE(Stopped == ERuntimeStatus::Ready && Allocations == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	Lease.Reset(); Store.Close();
	const auto OldGeneration = Work->Generation;
	REQUIRE(Work->Lease.IsValid() && Work->Lease.GetKey().Revision == 90 && Work->bDetached);
	for (std::uint64_t Seq = 1; Seq <= 4; ++Seq)
	{
		FRequestReply Reply; REQUIRE(S.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Metadata.Sequence == Seq
			&& Reply.Completion.Outcome == (Seq == 4 ? ERequestOutcome::Stopped : Seq == 3 ? ERequestOutcome::Cancelled : ERequestOutcome::Completed));
	}
	Work->ResultGeneration.store(OldGeneration);
	REQUIRE(F.Instance->Start(F.Owner) == ERuntimeStatus::Ready && F.Instance->StepTicks(F.Owner, 1, R) == ERuntimeStatus::Ready && Stage->Ignored > 0 && Stage->Generation != OldGeneration);
	Work->ResultGeneration.store(Stage->Generation);
	REQUIRE(F.Instance->StepTicks(F.Owner, 1, R) == ERuntimeStatus::Ready && Stage->Accepted > 0
		&& F.Instance->Stop() == ERuntimeStatus::Ready && Stage->Stops == 2);
	return true;
}
bool NativeHookFailure() noexcept
{
	FFixture F; FSource Source;
	auto Stage = RuntimeSupport::TryMakeShared<FStopStage>(10, ERuntimeStatus::Busy);
	REQUIRE(F.Prepare(Stage) && Source.Prepare(ShutdownConfig()) && F.Attach(Source));
	FRequestTicket Ticket; REQUIRE(Source.Submit(1, 100, Ticket) == ETransportStatus::Success);
	REQUIRE(F.Instance->Pause(F.Owner) == ERuntimeStatus::Ready);
	FRuntimeWorker Worker;
	REQUIRE(Worker.Start(F.Instance, F.Owner, {false}) == ERuntimeWorkerStatus::Ready
		&& Worker.RequestStop() == ERuntimeWorkerStatus::Ready && Worker.Join() == ERuntimeWorkerStatus::Ready);
	FRuntimeWorkerObservation O; FStageObservation S; FRequestReply Reply;
	REQUIRE(Worker.TryObserve(O) == ERuntimeWorkerStatus::Ready && O.Runtime.Lifecycle == ERuntimeLifecycle::Stopped
		&& O.Runtime.Stop.FirstFailure == ERuntimeStatus::Busy && O.Runtime.Stop.FailureCount == 1
		&& O.Status == ERuntimeWorkerStatus::RuntimeFailure && Worker.ReadStageObservation(10, S) == ERuntimeStatus::Ready
		&& S.LastStopStatus == ERuntimeStatus::Busy && Stage->Stops == 1
		&& Source.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Completion.Outcome == ERequestOutcome::Stopped);
	REQUIRE(Worker.Reset() == ERuntimeWorkerStatus::Ready && F.Instance->Start(F.Owner) == ERuntimeStatus::Ready
		&& F.Instance->Stop() == ERuntimeStatus::StageShutdownFailure && Stage->Stops == 2);
	return true;
}
bool AdoptionBudget() noexcept
{
	FOwnedPorts P; REQUIRE(P.Prepare());
	FEndpointRegistryDescription D; REQUIRE(P.Registry->Describe(D) == ETransportStatus::Success);
	auto Stage = RuntimeSupport::TryMakeShared<FStopStage>();
	const auto R = Registration(10, Stage);
	FRuntimeConfig C = ShutdownConfig(); FRuntimeCapacity Capacity;
	REQUIRE(FRuntimeInstance::Measure(C, Capacity, std::span{&R, 1}) == ERuntimeStatus::Ready);
	const auto Added = sizeof(FEndpointRegistry) + D.Capacity.ReservedBytes;
	C.MaxReservedBytes = Capacity.ReservedBytes + Added - 1;
	FFixture F; REQUIRE(F.Prepare(Stage, C)
		&& F.Instance->AttachRequestServer(F.Owner, std::move(P.Reader), std::move(P.Writer)) == ERuntimeStatus::Ready
		&& F.Instance->Pause(F.Owner) == ERuntimeStatus::Ready);
	FRuntimeObservation Before, After; REQUIRE(F.Instance->TryObserve(Before) == ERuntimeStatus::Ready);
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(F.Instance->AdoptEndpointRegistry(F.Owner, std::move(P.Registry)) == ERuntimeStatus::CapacityExceeded && P.Registry
		&& F.Instance->TryObserve(After) == ERuntimeStatus::Ready && Before == After
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	REQUIRE(F.Instance->Stop() == ERuntimeStatus::Ready);
	++C.MaxReservedBytes;
	REQUIRE(F.Instance->Prepare(C, std::span{&R, 1}) == ERuntimeStatus::Ready && F.Instance->Start(F.Owner) == ERuntimeStatus::Ready
		&& F.Instance->Pause(F.Owner) == ERuntimeStatus::Ready
		&& F.Instance->AdoptEndpointRegistry(F.Owner, std::move(P.Registry)) == ERuntimeStatus::Ready
		&& F.Instance->TryObserve(After) == ERuntimeStatus::Ready && After.Capacity.ReservedBytes == C.MaxReservedBytes);
	return true;
}
bool UnrelatedRegistry() noexcept
{
	FOwnedPorts Owned, External; REQUIRE(Owned.Prepare() && External.Prepare(30));
	FFixture F; auto Stage = RuntimeSupport::TryMakeShared<FStopStage>(); REQUIRE(F.Prepare(Stage)
		&& F.Instance->AttachRequestServer(F.Owner, std::move(Owned.Reader), std::move(Owned.Writer)) == ERuntimeStatus::Ready
		&& F.Instance->AttachRequestServer(F.Owner, std::move(External.Reader), std::move(External.Writer)) == ERuntimeStatus::Ready
		&& F.Instance->Pause(F.Owner) == ERuntimeStatus::Ready
		&& F.Instance->AdoptEndpointRegistry(F.Owner, std::move(Owned.Registry)) == ERuntimeStatus::Ready
		&& F.Instance->Stop() == ERuntimeStatus::Ready);
	REQUIRE(Owned.PortA.Send.TrySend(3, {}) == ETransportStatus::Closed && Owned.PortB.Send.TrySend(3, {}) == ETransportStatus::Closed);
	REQUIRE(External.PortA.Send.TrySend(3, {}) == ETransportStatus::Success);
	FWireMessage Event; REQUIRE(External.PortB.Receive.TryReceive(Event) == ETransportStatus::Success);
	FEndpointRegistryDescription D; REQUIRE(External.Registry->Describe(D) == ETransportStatus::Success && !D.bShutdown);
	FRequestTicket Ticket; REQUIRE(External.Producer.TryRequest({1, 0, 10, 5, {}}, nullptr, Ticket) == ETransportStatus::Closed);
	return true;
}
bool ResourceCycles() noexcept
{
	const auto Before = FWorkerPlatformTestAccess::ReadResources();
	for (std::size_t Index = 0; Index < 8; ++Index)
	{
		FOwnedPorts P; REQUIRE(P.Prepare());
		FFixture F; auto Stage = RuntimeSupport::TryMakeShared<FStopStage>(); REQUIRE(F.Prepare(Stage)
			&& F.Instance->AttachRequestServer(F.Owner, std::move(P.Reader), std::move(P.Writer)) == ERuntimeStatus::Ready
			&& F.Instance->Pause(F.Owner) == ERuntimeStatus::Ready
			&& F.Instance->AdoptEndpointRegistry(F.Owner, std::move(P.Registry)) == ERuntimeStatus::Ready);
		FRuntimeWorker Worker; REQUIRE(Worker.Start(F.Instance, F.Owner, {false}) == ERuntimeWorkerStatus::Ready
			&& Worker.RequestStop() == ERuntimeWorkerStatus::Ready && Worker.Join() == ERuntimeWorkerStatus::Ready && Stage->Stops == 1
			&& Worker.Reset() == ERuntimeWorkerStatus::Ready && FWorkerPlatformTestAccess::ReadResources() == Before);
		const auto R = Registration(10, Stage);
		REQUIRE(F.Instance->Prepare(ShutdownConfig(), std::span{&R, 1}) == ERuntimeStatus::Ready
			&& F.Instance->Start(F.Owner) == ERuntimeStatus::Ready && F.Instance->Stop() == ERuntimeStatus::Ready && Stage->Stops == 2);
	}
	return true;
}
bool AdoptionFailures() noexcept
{
	FFixture F; auto Stage = RuntimeSupport::TryMakeShared<FStopStage>(); REQUIRE(F.Prepare(Stage));
	RuntimeSupport::TUnique<FEndpointRegistry> Null;
	REQUIRE(F.Instance->Pause(F.Owner) == ERuntimeStatus::Ready && F.Instance->AdoptEndpointRegistry(F.Owner, std::move(Null)) == ERuntimeStatus::InvalidConfiguration);
	auto Empty = RuntimeSupport::TryMakeUnique<FEndpointRegistry>();
	REQUIRE(F.Instance->AdoptEndpointRegistry(F.Owner, std::move(Empty)) == ERuntimeStatus::InvalidConfiguration && Empty);
	FOwnedPorts Closed; REQUIRE(Closed.Prepare()); Closed.Registry->Shutdown();
	REQUIRE(F.Instance->AdoptEndpointRegistry(F.Owner, std::move(Closed.Registry)) == ERuntimeStatus::InvalidConfiguration && Closed.Registry);
	FOwnedPorts P; REQUIRE(P.Prepare());
	REQUIRE(F.Instance->Resume(F.Owner) == ERuntimeStatus::Ready
		&& F.Instance->AdoptEndpointRegistry(F.Owner, std::move(P.Registry)) == ERuntimeStatus::InvalidTransition && P.Registry
		&& F.Instance->Pause(F.Owner) == ERuntimeStatus::Ready);
	REQUIRE(F.Instance->AdoptEndpointRegistry(F.Owner, std::move(P.Registry)) == ERuntimeStatus::InvalidConfiguration && P.Registry);
	REQUIRE(F.Instance->AttachRequestServer(F.Owner, std::move(P.Reader), std::move(P.Writer)) == ERuntimeStatus::Ready);
	FRequestProducer Reverse; FReplyConsumer Replies; FRequestReader Reader; FReplyWriter Writer;
	REQUIRE(P.Registry->OpenRequestRoles(P.Pair, P.B, Reverse, Replies, Reader, Writer) == ETransportStatus::Success);
	REQUIRE(F.Instance->AdoptEndpointRegistry(F.Owner, std::move(P.Registry)) == ERuntimeStatus::InvalidConfiguration && P.Registry);
	REQUIRE(Writer.DrainAndClose(ERequestOutcome::Stopped, 0) == ETransportStatus::Success);
	REQUIRE(F.Instance->AdoptEndpointRegistry(F.Owner, std::move(P.Registry)) == ERuntimeStatus::Ready && !P.Registry);
	FOwnedPorts Second; REQUIRE(Second.Prepare());
	REQUIRE(F.Instance->AdoptEndpointRegistry(F.Owner, std::move(Second.Registry)) == ERuntimeStatus::InvalidTransition && Second.Registry);
	return true;
}
}

int main(int Argc, char** Argv)
{
	using namespace Nexus::AIRuntime::Tests;
	if (Argc != 2) { return 2; }
	const std::string_view Case = Argv[1];
	return (Case == "hooks" ? Hooks() : Case == "candidates" ? Candidates() : Case == "replay" ? ReplayHooks()
		: Case == "destructor" ? ManualDestruction() : Case == "owned" ? OwnedAndParked() : Case == "history" ? FullHistoryAndLateWork()
		: Case == "nativefailure" ? NativeHookFailure() : Case == "budget" ? AdoptionBudget() : Case == "unrelated" ? UnrelatedRegistry() : Case == "cycles" ? ResourceCycles()
		: Case == "adoption" ? AdoptionFailures() : false) ? 0 : 1;
}
