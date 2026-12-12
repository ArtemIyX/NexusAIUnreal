#include "AITransport/EndpointRegistry.h"
#include "RequestState.h"
#include "TransportAllocationProbe.h"
#include "RequestTestHooks.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"

#include <barrier>
#include <cstdio>
#include <limits>
#include <memory>
#include <string_view>
#include <thread>

namespace Nexus::AITransport::Tests
{
struct FChannelTestAccess
{
	template <typename H, std::size_t N> static void Seed(TSpscChannel<H, N>& Channel) noexcept
	{
		const auto Cursor = TSpscChannel<H, N>::CursorMask - 1;
		Channel.ReadCursor.store(Cursor);
		Channel.WriteState.store(Cursor);
	}
};
struct FRequestTestAccess
{
	static FRequestCutoff Split(const FRequestCutoff& Data, const FRequestCutoff& Control) noexcept
	{
		auto Result = Data;
		Result.Cancels = Control.Cancels;
		return Result;
	}
	static bool CreditsReturned(const FRequestChannel& Channel) noexcept
	{
		return Channel.State->Outstanding.load(std::memory_order_acquire) == 0
			&& Channel.State->Records.load(std::memory_order_acquire) == 0;
	}
	static void Exhaust(FRequestChannel& Channel) noexcept
	{
		for (auto& Slot : Channel.State->Slots)
		{
			Slot.Control.store(RequestWord(MaxRequestGeneration, ERequestPhase::Free));
		}
	}
};
bool Check(bool Passed, const char* What)
{
	if (!Passed)
	{
		std::fprintf(stderr, "FAILED: %s\n", What);
	}
	return Passed;
}
#define REQUIRE(Expression) do { if (!Check((Expression), #Expression)) { return false; } } while (false)
constexpr FPairHandle Pair{41, 5, 0};
constexpr FEndpointHandle A{41, 11, 1};
constexpr FEndpointHandle B{41, 22, 2};
constexpr std::array<std::byte, 3> Bytes{std::byte{1}, std::byte{2}, std::byte{3}};
FRequestLimits Limits(std::uint32_t Count = 2)
{
	FRequestLimits Result;
	Result.MaxOutstanding = Count;
	Result.RequestQueueSlots = Count;
	Result.CancelQueueSlots = Count;
	Result.TraceRecords = Count;
	return Result;
}
struct FFixture
{
	FRequestChannel Channel;
	FRequestProducer Producer;
	FReplyConsumer Replies;
	FRequestReader Reader;
	FReplyWriter Writer;
	bool Start(FRequestLimits Config = Limits())
	{
		return Channel.Prepare(Config, Pair, A, B) == ETransportStatus::Success
			&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == ETransportStatus::Success;
	}
	bool Send(std::uint64_t Sequence, FRequestTicket& Ticket, const FSnapshotLease* Snapshot = nullptr)
	{
		return Producer.TryRequest({Sequence, 0, 77, 9, Bytes}, Snapshot, Ticket) == ETransportStatus::Success;
	}
	bool Take(FOwnedRequest& Out)
	{
		FRequestCutoff Cutoff;
		return Reader.CaptureCutoff(Cutoff) == ETransportStatus::Success
			&& Reader.TryTakeThrough(Cutoff, Out) == ETransportStatus::Success;
	}
	bool Complete(FOwnedRequest& Owned, std::uint64_t Tick = 1)
	{
		return Writer.Complete(std::move(Owned), {Tick, Tick, Tick, ERequestOutcome::Completed, 19}, Bytes) == ETransportStatus::Success;
	}
};

bool Capacity()
{
	FFixture Flow;
	REQUIRE(Flow.Start());
	FRequestTicket First;
	FRequestTicket Second;
	REQUIRE(Flow.Send(1, First));
	REQUIRE(Flow.Send(2, Second));
	FRequestTicket Untouched = First;
	REQUIRE(Flow.Producer.TryRequest({3, 0, 77, 9, Bytes}, nullptr, Untouched) == ETransportStatus::RequestCapacity);
	REQUIRE(Untouched == First);
	FOwnedRequest Owned;
	REQUIRE(Flow.Take(Owned) && Flow.Complete(Owned));
	REQUIRE(Flow.Producer.TryRequest({3, 0, 77, 9, Bytes}, nullptr, Untouched) == ETransportStatus::RequestCapacity);
	FRequestReply Reply;
	REQUIRE(Flow.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Metadata.Ticket == First);
	REQUIRE(Flow.Send(3, Untouched));
	REQUIRE(Untouched.Generation != First.Generation && Untouched.Slot == First.Slot);
	REQUIRE(Flow.Producer.TryCancel(First) == ETransportStatus::StaleTicket);
	REQUIRE(Flow.Writer.Complete(std::move(Owned), {1, {}, 1, ERequestOutcome::Completed, 1}, {}) == ETransportStatus::AlreadyCompleted);
	REQUIRE(Flow.Writer.DrainAndClose(ERequestOutcome::Disconnected, 4) == ETransportStatus::Success);
	REQUIRE(Flow.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Completion.Outcome == ERequestOutcome::Disconnected);
	REQUIRE(Flow.Replies.TryReceive(Reply) == ETransportStatus::Success);
	const auto Saved = Reply.Metadata;
	REQUIRE(Flow.Replies.TryReceive(Reply) == ETransportStatus::Closed && Reply.Metadata.Ticket == Saved.Ticket);
	return true;
}

bool Cutoffs()
{
	FFixture Flow;
	REQUIRE(Flow.Start());
	FRequestCutoff Before;
	REQUIRE(Flow.Reader.CaptureCutoff(Before) == ETransportStatus::Success);
	FRequestTicket Ticket;
	REQUIRE(Flow.Send(1, Ticket));
	REQUIRE(Flow.Producer.TryCancel(Ticket) == ETransportStatus::Success);
	FRequestCutoff After;
	REQUIRE(Flow.Reader.CaptureCutoff(After) == ETransportStatus::Success);
	const auto Split = FRequestTestAccess::Split(Before, After);
	FRequestCancel Cancel;
	REQUIRE(Flow.Reader.TryTakeCancelThrough(Split, Cancel) == ETransportStatus::Success);
	REQUIRE(Flow.Reader.AdmitCancel(Cancel, 5) == ETransportStatus::Success);
	FOwnedRequest Owned;
	REQUIRE(Flow.Reader.TryTakeThrough(Split, Owned) == ETransportStatus::Empty && !Owned.IsValid());
	REQUIRE(Flow.Reader.TryTakeThrough(After, Owned) == ETransportStatus::Success);
	REQUIRE(Owned.GetCancelAdmissionTick() == 5);
	REQUIRE(Flow.Complete(Owned, 6));
	FRequestReply Reply;
	REQUIRE(Flow.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Completion.Outcome == ERequestOutcome::Cancelled);
	REQUIRE(Flow.Send(2, Ticket));
	REQUIRE(Flow.Take(Owned));
	FRequestCutoff Captured;
	REQUIRE(Flow.Reader.CaptureCutoff(Captured) == ETransportStatus::Success);
	REQUIRE(Flow.Producer.TryCancel(Ticket) == ETransportStatus::Success);
	REQUIRE(Flow.Reader.TryTakeCancelThrough(Captured, Cancel) == ETransportStatus::Empty);
	REQUIRE(!Owned.GetCancelAdmissionTick());
	REQUIRE(Flow.Complete(Owned, 7));
	REQUIRE(Flow.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Completion.Outcome == ERequestOutcome::Completed);
	REQUIRE(Flow.Reader.CaptureCutoff(After) == ETransportStatus::Success);
	REQUIRE(Flow.Reader.TryTakeCancelThrough(After, Cancel) == ETransportStatus::Success);
	REQUIRE(Flow.Reader.AdmitCancel(Cancel, 8) == ETransportStatus::StaleTicket);
	REQUIRE(Flow.Send(3, Ticket));
	REQUIRE(Flow.Producer.TryCancel(Ticket) == ETransportStatus::Success);
	REQUIRE(Flow.Producer.TryCancel(Ticket) == ETransportStatus::Success);
	REQUIRE(Flow.Producer.TryCancel(Ticket) == ETransportStatus::Full);
	REQUIRE(Flow.Reader.CaptureCutoff(After) == ETransportStatus::Success);
	for (unsigned Index = 0; Index < 2; ++Index)
	{
		REQUIRE(Flow.Reader.TryTakeCancelThrough(After, Cancel) == ETransportStatus::Success);
		REQUIRE(Flow.Reader.AdmitCancel(Cancel, 9 + Index) == ETransportStatus::Success);
	}
	REQUIRE(Flow.Take(Owned) && Owned.GetCancelAdmissionTick() == 9);
	REQUIRE(Flow.Complete(Owned));
	return true;
}

bool Snapshots()
{
	FFixture Flow;
	REQUIRE(Flow.Start());
	FSnapshotLease Lease;
	{
		FSnapshotStore Store;
		REQUIRE(Store.Prepare({3, 8, 4, 4096}) == ETransportStatus::Success);
		REQUIRE(Store.TryPublish(7, 44, Bytes) == ETransportStatus::Success);
		REQUIRE(Store.TryAcquireLatest(Lease) == ETransportStatus::Success);
		FRequestTicket Ticket;
		REQUIRE(Flow.Send(1, Ticket, &Lease));
		REQUIRE(Store.TryPublish(8, 45, {}) == ETransportStatus::Success);
	}
	Lease.Reset();
	FOwnedRequest Owned;
	REQUIRE(Flow.Take(Owned));
	FRequestSnapshotView View;
	REQUIRE(Owned.GetSnapshotView(View) == ETransportStatus::Success && View.bPresent
		&& View.Schema == 7 && View.Key.Revision == 44 && std::ranges::equal(View.Bytes, Bytes));
	FSnapshotLease Retained;
	REQUIRE(Owned.CloneSnapshot(Retained) == ETransportStatus::Success);
	FAdmissionCredit Credit = Owned.TakeAdmissionCredit();
	REQUIRE(Credit.IsValid() && !Owned.TakeAdmissionCredit().IsValid());
	FRequestCompletion Completion{1, 1, 2, ERequestOutcome::Completed, 9};
	std::array<std::byte, MaxInlinePayloadBytes + 1> TooLarge{};
	REQUIRE(Flow.Writer.Complete(std::move(Owned), Completion, TooLarge, std::move(Retained)) == ETransportStatus::InvalidPayload);
	REQUIRE(Owned.IsValid() && Retained.IsValid());
	REQUIRE(Flow.Writer.Complete(std::move(Owned), Completion, Bytes, std::move(Retained)) == ETransportStatus::Success);
	REQUIRE(!Retained.IsValid());
	FRequestReply Reply;
	REQUIRE(Flow.Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Snapshot.IsValid()
		&& Reply.Snapshot.GetKey().Revision == 44 && std::ranges::equal(Reply.Snapshot.GetBytes(), Bytes));
	// Completed trace credits remain reserved independently of reply consumption.
	FRequestTicket Ticket;
	REQUIRE(Flow.Send(2, Ticket));
	REQUIRE(Flow.Take(Owned));
	FAdmissionCredit Other = Owned.TakeAdmissionCredit();
	REQUIRE(Flow.Complete(Owned));
	REQUIRE(Flow.Replies.TryReceive(Reply) == ETransportStatus::Success);
	REQUIRE(Flow.Producer.TryRequest({3, 0, 1, 1, {}}, nullptr, Ticket) == ETransportStatus::RecordingFull);
	Credit.Reset();
	REQUIRE(Flow.Send(3, Ticket));
	REQUIRE(Flow.Writer.DrainAndClose(ERequestOutcome::Stopped, 4) == ETransportStatus::Success);
	return true;
}

bool Failures()
{
	FChannelCapacity Measured;
	auto Config = Limits();
	REQUIRE(FRequestChannel::Measure(Config, Measured) == ETransportStatus::Success && Measured.AllocationCount == 6);
	for (std::size_t Index = 0; Index < Measured.AllocationCount; ++Index)
	{
		FRequestChannel Channel;
		REQUIRE(Channel.Prepare(Config, Pair, A, B) == ETransportStatus::Success);
		{
			const RuntimeSupport::FAllocationFailureScope Failure(Index);
			REQUIRE(Channel.Prepare(Config, Pair, A, B) == ETransportStatus::AllocationFailure);
		}
		FRequestProducer Producer;
		FReplyConsumer Replies;
		FRequestReader Reader;
		FReplyWriter Writer;
		REQUIRE(Channel.OpenRoles(Producer, Replies, Reader, Writer) == ETransportStatus::Success);
		FRequestTicket Ticket;
		REQUIRE(Producer.TryRequest({1, 0, 1, 1, {}}, nullptr, Ticket) == ETransportStatus::Success);
		REQUIRE(Writer.DrainAndClose(ERequestOutcome::Stopped, 0) == ETransportStatus::Success);
	}
	Config.MaxReservedBytes = Measured.ReservedBytes - 1;
	FChannelCapacity Unchanged{11, 22};
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FRequestChannel::Measure(Config, Unchanged) == ETransportStatus::CapacityExceeded && Unchanged.ReservedBytes == 11);
	REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	Config.MaxReservedBytes = Measured.ReservedBytes;
	FRequestChannel Exact;
	const auto PrepareAttempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Exact.Prepare(Config, Pair, A, B) == ETransportStatus::Success);
	REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() - PrepareAttempts == Measured.AllocationCount);
	Config.MaxOutstanding = 0;
	REQUIRE(FRequestChannel::Measure(Config, Unchanged) == ETransportStatus::InvalidConfiguration);
	Config = Limits();
	Config.TraceRecords = 1;
	REQUIRE(FRequestChannel::Measure(Config, Unchanged) == ETransportStatus::InvalidConfiguration);
	FEndpointRegistryConfig RegistryConfig;
	RegistryConfig.MaxEndpoints = 2;
	RegistryConfig.MaxActivePairs = 1;
	RegistryConfig.PairStorageSlots = 1;
	RegistryConfig.Channel = {2, 8, 65536};
	RegistryConfig.bEnableRequests = true;
	RegistryConfig.Requests = Limits(1);
	FChannelCapacity RegistryMeasured;
	REQUIRE(FEndpointRegistry::Measure(RegistryConfig, RegistryMeasured) == ETransportStatus::Success);
	for (std::size_t Index = 0; Index < RegistryMeasured.AllocationCount; ++Index)
	{
		FEndpointRegistry Registry;
		REQUIRE(Registry.Prepare(RegistryConfig) == ETransportStatus::Success);
		FEndpointHandle First;
		FEndpointHandle Second;
		REQUIRE(Registry.RegisterEndpoint(1, First) == ETransportStatus::Success);
		REQUIRE(Registry.RegisterEndpoint(2, Second) == ETransportStatus::Success);
		{
			const RuntimeSupport::FAllocationFailureScope Failure(Index);
			REQUIRE(Registry.Prepare(RegistryConfig) == ETransportStatus::AllocationFailure);
		}
		FPairHandle Bound;
		FDuplexPort PortA;
		FDuplexPort PortB;
		REQUIRE(Registry.Connect(First, Second, Bound, PortA, PortB) == ETransportStatus::Success);
		FRequestProducer Producer;
		FReplyConsumer Replies;
		FRequestReader Reader;
		FReplyWriter Writer;
		REQUIRE(Registry.OpenRequestRoles(Bound, First, Producer, Replies, Reader, Writer) == ETransportStatus::Success);
		FRequestTicket Ticket;
		REQUIRE(Producer.TryRequest({1, 0, 1, 1, Bytes}, nullptr, Ticket) == ETransportStatus::Success);
		REQUIRE(Writer.DrainAndClose(ERequestOutcome::Stopped, 1) == ETransportStatus::Success);
	}
	return true;
}

bool Lifetimes()
{
	FRequestProducer Producer;
	FReplyConsumer Replies;
	FRequestReader Reader;
	FReplyWriter Writer;
	{
		FRequestChannel Channel;
		REQUIRE(Channel.Prepare(Limits(), Pair, A, B) == ETransportStatus::Success);
		REQUIRE(Channel.OpenRoles(Producer, Replies, Reader, Writer) == ETransportStatus::Success);
		FRequestTicket Ticket;
		REQUIRE(Producer.TryRequest({1, 0, 1, 1, Bytes}, nullptr, Ticket) == ETransportStatus::Success);
	}
	FOwnedRequest Owned;
	FRequestCutoff Cutoff;
	REQUIRE(Reader.CaptureCutoff(Cutoff) == ETransportStatus::Success && Cutoff.IsClosed());
	REQUIRE(Reader.TryTakeThrough(Cutoff, Owned) == ETransportStatus::Success);
	REQUIRE(Writer.DrainAndClose(ERequestOutcome::Stopped, 3) == ETransportStatus::Success);
	REQUIRE(!Owned.IsValid());
	FRequestReply Reply;
	REQUIRE(Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Completion.Outcome == ERequestOutcome::Stopped);
	REQUIRE(Replies.TryReceive(Reply) == ETransportStatus::Closed);
	FRequestChannel Reusable;
	REQUIRE(Reusable.Prepare(Limits(1), Pair, A, B) == ETransportStatus::Success);
	REQUIRE(Reusable.OpenRoles(Producer, Replies, Reader, Writer) == ETransportStatus::Success);
	REQUIRE(Reusable.ResetQuiescent() == ETransportStatus::Busy);
	Producer = {};
	Replies = {};
	Reader = {};
	Writer = {};
	REQUIRE(Reusable.ResetQuiescent() == ETransportStatus::Success);
	FRequestTestAccess::Exhaust(Reusable);
	REQUIRE(Reusable.OpenRoles(Producer, Replies, Reader, Writer) == ETransportStatus::Success);
	FRequestTicket Ticket;
	REQUIRE(Producer.TryRequest({1, 0, 1, 1, {}}, nullptr, Ticket) == ETransportStatus::IdentityExhausted);
	return true;
}

bool PublicationRaces()
{
	FFixture Flow;
	REQUIRE(Flow.Start(Limits(1)));
	auto Arm = [](FRequestPublicationSeam& Seam)
	{
		Seam.Reached.store(false);
		Seam.Release.store(false);
		Seam.Enabled.store(true);
	};
	auto Wait = [](FRequestPublicationSeam& Seam)
	{
		while (!Seam.Reached.load(std::memory_order_acquire))
		{
			Seam.Reached.wait(false, std::memory_order_acquire);
		}
	};
	auto Release = [](FRequestPublicationSeam& Seam)
	{
		Seam.Release.store(true, std::memory_order_release);
		Seam.Release.notify_all();
	};
	Arm(RequestPublished);
	FRequestTicket Ticket;
	bool Sent = false;
	std::thread Sender([&] { Sent = Flow.Send(1, Ticket); });
	Wait(RequestPublished);
	FOwnedRequest Owned;
	const bool Took = Flow.Take(Owned);
	const auto PublishedTicket = Owned.GetMetadata().Ticket;
	const bool Completed = Took && Flow.Complete(Owned);
	FRequestReply Reply;
	const bool Received = Flow.Replies.TryReceive(Reply) == ETransportStatus::Success;
	Release(RequestPublished);
	Sender.join();
	RequestPublished.Enabled.store(false);
	REQUIRE(Sent && Took && Completed && Received && Ticket == PublishedTicket && Reply.Metadata.Ticket == Ticket);
	REQUIRE(Flow.Send(2, Ticket) && Flow.Take(Owned));
	Arm(ReplyPublished);
	bool Replied = false;
	std::thread Server([&] { Replied = Flow.Complete(Owned); });
	Wait(ReplyPublished);
	const bool ReceivedBeforeReturn = Flow.Replies.TryReceive(Reply) == ETransportStatus::Success;
	FRequestTicket Replacement;
	const bool Reused = Flow.Send(3, Replacement);
	Release(ReplyPublished);
	Server.join();
	ReplyPublished.Enabled.store(false);
	REQUIRE(Replied && ReceivedBeforeReturn && Reused && Replacement.Generation > Ticket.Generation);
	REQUIRE(Flow.Take(Owned) && Owned.GetMetadata().Sequence == 3 && Flow.Complete(Owned));
	return true;
}

bool Registry()
{
	FRequestProducer Producer;
	FReplyConsumer Replies;
	FRequestReader Reader;
	FReplyWriter Writer;
	FEndpointRegistryConfig Config;
	Config.MaxEndpoints = 2;
	Config.MaxActivePairs = 1;
	Config.PairStorageSlots = 1;
	Config.Channel = {2, 8, 65536};
	Config.bEnableRequests = true;
	Config.Requests = Limits();
	Config.bEnableSnapshots = true;
	Config.Snapshots = {3, 8, 8, 4096};
	auto Registry = std::make_unique<FEndpointRegistry>();
	REQUIRE(Registry->Prepare(Config) == ETransportStatus::Success);
	FEndpointHandle First;
	FEndpointHandle Second;
	FPairHandle Bound;
	FDuplexPort PortA;
	FDuplexPort PortB;
	REQUIRE(Registry->RegisterEndpoint(1, First) == ETransportStatus::Success);
	REQUIRE(Registry->RegisterEndpoint(2, Second) == ETransportStatus::Success);
	REQUIRE(Registry->Connect(First, Second, Bound, PortA, PortB) == ETransportStatus::Success);
	REQUIRE(Registry->OpenRequestRoles(Bound, First, Producer, Replies, Reader, Writer) == ETransportStatus::Success);
	REQUIRE(PortA.Send.TryPublishSnapshot(9, 1, Bytes) == ETransportStatus::Success);
	FSnapshotLease Lease;
	REQUIRE(PortA.Send.TryAcquirePublishedSnapshot(Lease) == ETransportStatus::Success);
	FRequestTicket Ticket;
	REQUIRE(Producer.TryRequest({1, 0, 1, 1, Bytes}, &Lease, Ticket) == ETransportStatus::Success);
	Lease.Reset();
	// Filling ordinary events cannot consume reserved reply capacity.
	REQUIRE(PortA.Send.TrySend(1, Bytes) == ETransportStatus::Success);
	REQUIRE(PortA.Send.TrySend(1, Bytes) == ETransportStatus::Success);
	REQUIRE(Registry->DisconnectPair(Bound) == ETransportStatus::Success);
	PortA = {};
	PortB = {};
	REQUIRE(Registry->ReclaimRetired() == 0);
	Registry.reset();
	REQUIRE(Writer.DrainAndClose(ERequestOutcome::Disconnected, 2) == ETransportStatus::Success);
	FRequestReply Reply;
	REQUIRE(Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Metadata.Ticket == Ticket);
	return true;
}

bool Rollback()
{
	FFixture Flow;
	auto Config = Limits(4);
	Config.RequestQueueSlots = 1;
	Config.InputSnapshotClones = 0;
	REQUIRE(Flow.Start(Config));
	FSnapshotStore Store;
	REQUIRE(Store.Prepare({3, 8, 2, 4096}) == ETransportStatus::Success);
	REQUIRE(Store.TryPublish(1, 1, Bytes) == ETransportStatus::Success);
	FSnapshotLease Lease;
	REQUIRE(Store.TryAcquireLatest(Lease) == ETransportStatus::Success);
	FRequestTicket First;
	REQUIRE(Flow.Send(1, First));
	FRequestTicket Untouched = First;
	REQUIRE(Flow.Producer.TryRequest({2, 0, 1, 1, Bytes}, &Lease, Untouched) == ETransportStatus::Full);
	REQUIRE(Untouched == First && Lease.IsValid());
	FSnapshotLease Extra;
	REQUIRE(Lease.TryClone(Extra) == ETransportStatus::Success);
	FOwnedRequest Owned;
	REQUIRE(Flow.Take(Owned));
	REQUIRE(Flow.Producer.TryRequest({2, 0, 1, 1, Bytes}, &Lease, Untouched) == ETransportStatus::LeaseLimit);
	REQUIRE(Untouched == First);
	Extra.Reset();
	REQUIRE(Flow.Send(2, Untouched, &Lease));
	REQUIRE(Flow.Complete(Owned));
	REQUIRE(Flow.Take(Owned));
	Lease.Reset();
	FRequestSnapshotView View;
	REQUIRE(Owned.GetSnapshotView(View) == ETransportStatus::Success && View.bPresent);
	REQUIRE(Flow.Complete(Owned));
	REQUIRE(Flow.Writer.DrainAndClose(ERequestOutcome::Stopped, 3) == ETransportStatus::Success);
	return true;
}

bool ChannelCutoffs()
{
	TSpscChannel<std::uint64_t, 0> Channel;
	TSpscChannel<std::uint64_t, 0> Other;
	REQUIRE(Channel.Prepare({2, 0, 1024}) == ETransportStatus::Success);
	REQUIRE(Other.Prepare({2, 0, 1024}) == ETransportStatus::Success);
	FChannelTestAccess::Seed(Channel);
	REQUIRE(Channel.TryPush({1}) == ETransportStatus::Success);
	FChannelCutoff Cutoff;
	REQUIRE(Channel.CaptureCutoff(Cutoff) == ETransportStatus::Success);
	REQUIRE(Channel.TryPush({2}) == ETransportStatus::Success);
	decltype(Channel)::FMessage Message;
	Message.Header = 123;
	REQUIRE(Other.TryPopThrough(Cutoff, Message) == ETransportStatus::StaleCutoff && Message.Header == 123);
	REQUIRE(Channel.TryPopThrough(Cutoff, Message) == ETransportStatus::Success && Message.Header == 1);
	REQUIRE(Channel.TryPopThrough(Cutoff, Message) == ETransportStatus::Empty && Message.Header == 1);
	REQUIRE(Channel.TryPop(Message) == ETransportStatus::Success && Message.Header == 2);
	REQUIRE(Channel.TryPopThrough(Cutoff, Message) == ETransportStatus::StaleCutoff);
	REQUIRE(Channel.ResetQuiescent() == ETransportStatus::Success);
	REQUIRE(Channel.TryPopThrough(Cutoff, Message) == ETransportStatus::StaleCutoff);
	return true;
}

bool Reclaim()
{
	FEndpointRegistry Registry;
	FEndpointRegistryConfig Config;
	Config.MaxEndpoints = 2;
	Config.MaxActivePairs = 1;
	Config.PairStorageSlots = 1;
	Config.Channel = {2, 8, 65536};
	Config.bEnableRequests = true;
	Config.Requests = Limits();
	Config.bEnableSnapshots = true;
	Config.Snapshots = {3, 8, 8, 4096};
	REQUIRE(Registry.Prepare(Config) == ETransportStatus::Success);
	FEndpointHandle First;
	FEndpointHandle Second;
	FPairHandle Bound;
	FDuplexPort PortA;
	FDuplexPort PortB;
	REQUIRE(Registry.RegisterEndpoint(1, First) == ETransportStatus::Success);
	REQUIRE(Registry.RegisterEndpoint(2, Second) == ETransportStatus::Success);
	REQUIRE(Registry.Connect(First, Second, Bound, PortA, PortB) == ETransportStatus::Success);
	FRequestProducer Producer;
	FReplyConsumer Replies;
	FRequestReader Reader;
	FReplyWriter Writer;
	REQUIRE(Registry.OpenRequestRoles(Bound, First, Producer, Replies, Reader, Writer) == ETransportStatus::Success);
	REQUIRE(PortA.Send.TryPublishSnapshot(9, 1, Bytes) == ETransportStatus::Success);
	FSnapshotLease Lease;
	REQUIRE(PortA.Send.TryAcquirePublishedSnapshot(Lease) == ETransportStatus::Success);
	FRequestTicket Ticket;
	REQUIRE(Producer.TryRequest({1, 0, 1, 1, Bytes}, &Lease, Ticket) == ETransportStatus::Success);
	Lease.Reset();
	REQUIRE(Registry.DisconnectPair(Bound) == ETransportStatus::Success);
	PortA = {};
	PortB = {};
	Producer = {};
	Replies = {};
	REQUIRE(Registry.ReclaimRetired() == 0);
	Reader = {};
	Writer = {};
	// The only retained snapshot pin is inside the unconsumed request ledger.
	REQUIRE(Registry.ReclaimRetired() == 1);
	REQUIRE(Registry.Connect(First, Second, Bound, PortA, PortB) == ETransportStatus::Success);
	return true;
}

bool CloneBank()
{
	FFixture Flow;
	REQUIRE(Flow.Start(Limits(1)));
	FSnapshotLease Source;
	FSnapshotLease Backend;
	FSnapshotLease Last;
	{
		FSnapshotStore Store;
		REQUIRE(Store.Prepare({3, 8, 6, 4096}) == ETransportStatus::Success);
		REQUIRE(Store.TryPublish(7, 44, Bytes) == ETransportStatus::Success);
		REQUIRE(Store.TryAcquireLatest(Source) == ETransportStatus::Success);
		FRequestTicket Ticket;
		REQUIRE(Flow.Send(1, Ticket, &Source));
		FSnapshotLease ExtraA;
		FSnapshotLease ExtraB;
		FSnapshotLease Failed;
		REQUIRE(Source.TryClone(ExtraA) == ETransportStatus::Success);
		REQUIRE(Source.TryClone(ExtraB) == ETransportStatus::Success);
		REQUIRE(Source.TryClone(Failed) == ETransportStatus::LeaseLimit);
		FOwnedRequest Owned;
		REQUIRE(Flow.Take(Owned) && Owned.GetSnapshotCloneBudget() == 2);
		REQUIRE(Owned.CloneSnapshot(Backend) == ETransportStatus::Success);
		REQUIRE(Owned.CloneSnapshot(Last) == ETransportStatus::Success);
		REQUIRE(Backend.GetKey().Revision == 44 && std::ranges::equal(Backend.GetBytes(), Bytes));
		const auto Preserved = Last.GetKey();
		REQUIRE(Owned.CloneSnapshot(Last) == ETransportStatus::CloneBudgetExhausted && Last.GetKey() == Preserved);
		Backend.Reset();
		// Returning global pool quota never replenishes a ticket's lifetime operation budget.
		REQUIRE(Owned.CloneSnapshot(Last) == ETransportStatus::CloneBudgetExhausted && Last.GetKey() == Preserved);
		REQUIRE(Flow.Complete(Owned));
		FRequestReply Reply;
		REQUIRE(Flow.Replies.TryReceive(Reply) == ETransportStatus::Success);
		ExtraA.Reset();
		ExtraB.Reset();
		Last.Reset();
		REQUIRE(Flow.Send(2, Ticket, &Source) && Flow.Take(Owned));
		REQUIRE(Owned.CloneSnapshot(Backend) == ETransportStatus::Success);
		REQUIRE(Flow.Writer.DrainAndClose(ERequestOutcome::Stopped, 3) == ETransportStatus::Success);
		REQUIRE(!Owned.IsValid() && Backend.GetKey().Revision == 44);
		Source.Reset();
	}
	// Final backend release may run on another external thread after store and flow closure.
	bool Read = false;
	std::thread Releaser([Lease = std::move(Backend), &Read]() mutable
	{
		Read = Lease.IsValid() && Lease.GetKey().Revision == 44 && Lease.GetBytes()[2] == std::byte{3};
		Lease.Reset();
	});
	Releaser.join();
	REQUIRE(Read);
	return true;
}

bool CloneRollback()
{
	FFixture Flow;
	REQUIRE(Flow.Start(Limits(1)));
	FSnapshotStore Store;
	REQUIRE(Store.Prepare({3, 8, 4, 4096}) == ETransportStatus::Success);
	REQUIRE(Store.TryPublish(1, 1, Bytes) == ETransportStatus::Success);
	FSnapshotLease Source;
	FSnapshotLease External;
	REQUIRE(Store.TryAcquireLatest(Source) == ETransportStatus::Success);
	REQUIRE(Source.TryClone(External) == ETransportStatus::Success);
	FRequestTicket Ticket{Pair, A, 123, 123, 123};
	const auto Saved = Ticket;
	// Input + first bank lease fit; the second reservation fails transactionally.
	REQUIRE(Flow.Producer.TryRequest({1, 0, 1, 1, Bytes}, &Source, Ticket) == ETransportStatus::LeaseLimit);
	REQUIRE(Ticket == Saved && Source.IsValid());
	FSnapshotLease AvailableA;
	FSnapshotLease AvailableB;
	REQUIRE(Source.TryClone(AvailableA) == ETransportStatus::Success);
	REQUIRE(Source.TryClone(AvailableB) == ETransportStatus::Success);
	AvailableA.Reset();
	AvailableB.Reset();
	External.Reset();
	REQUIRE(Flow.Send(1, Ticket, &Source));
	FOwnedRequest Owned;
	REQUIRE(Flow.Take(Owned));
	REQUIRE(Flow.Complete(Owned));
	FRequestReply Reply;
	REQUIRE(Flow.Replies.TryReceive(Reply) == ETransportStatus::Success);
	REQUIRE(Flow.Send(2, Ticket, &Source));
	REQUIRE(Flow.Writer.DrainAndClose(ERequestOutcome::Stopped, 2) == ETransportStatus::Success);
	REQUIRE(Source.TryClone(AvailableA) == ETransportStatus::Success);
	REQUIRE(Source.TryClone(AvailableB) == ETransportStatus::Success);
	AvailableA.Reset();
	AvailableB.Reset();
	FFixture Zero;
	auto ZeroLimits = Limits(1);
	ZeroLimits.InputSnapshotClones = 0;
	FChannelCapacity Measured;
	REQUIRE(FRequestChannel::Measure(ZeroLimits, Measured) == ETransportStatus::Success && Measured.AllocationCount == 5);
	REQUIRE(Zero.Start(ZeroLimits) && Zero.Send(1, Ticket, &Source) && Zero.Take(Owned));
	REQUIRE(Owned.GetSnapshotCloneBudget() == 0 && Owned.CloneSnapshot(AvailableA) == ETransportStatus::CloneBudgetExhausted);
	REQUIRE(Zero.Complete(Owned));
	REQUIRE(Zero.Replies.TryReceive(Reply) == ETransportStatus::Success);
	REQUIRE(Zero.Send(2, Ticket) && Zero.Take(Owned));
	REQUIRE(Owned.CloneSnapshot(AvailableA) == ETransportStatus::Empty && !AvailableA.IsValid());
	ZeroLimits.InputSnapshotClones = 65;
	REQUIRE(FRequestChannel::Measure(ZeroLimits, Measured) == ETransportStatus::InvalidConfiguration);
	return true;
}

bool Descriptions()
{
	FEndpointRegistry Registry;
	FEndpointRegistryDescription Description;
	Description.Identity = 123;
	Description.Capacity = {456, 789};
	REQUIRE(Registry.Describe(Description) == ETransportStatus::NotPrepared
		&& Description.Identity == 123 && Description.Capacity.ReservedBytes == 456);
	REQUIRE(Registry.ValidateOwnedRequestBindings({}) == ETransportStatus::NotPrepared);
	FEndpointRegistryConfig Config;
	Config.MaxEndpoints = 2;
	Config.MaxActivePairs = 1;
	Config.PairStorageSlots = 1;
	Config.Channel = {2, 8, 65536};
	Config.bEnableRequests = true;
	Config.Requests = Limits();
	FChannelCapacity Measured;
	REQUIRE(FEndpointRegistry::Measure(Config, Measured) == ETransportStatus::Success);
	Config.MaxReservedBytes = Measured.ReservedBytes - 1;
	REQUIRE(Registry.Prepare(Config) == ETransportStatus::CapacityExceeded);
	Config.MaxReservedBytes = Measured.ReservedBytes;
	REQUIRE(Registry.Prepare(Config) == ETransportStatus::Success);
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	AllocationProbe::Begin();
	bool Described = true;
	for (unsigned Index = 0; Index < 1000; ++Index)
	{
		Described = Described && Registry.Describe(Description) == ETransportStatus::Success;
	}
	const auto Allocated = AllocationProbe::End();
	REQUIRE(Described && Allocated == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	REQUIRE(Description.Identity != 0 && !Description.bShutdown && Description.Capacity == Measured
		&& Description.Config.MaxReservedBytes == Measured.ReservedBytes && Description.Config.bEnableRequests
		&& Description.Config.Requests.InputSnapshotClones == Config.Requests.InputSnapshotClones);
	FEndpointHandle First;
	FEndpointHandle Second;
	FPairHandle Bound;
	FDuplexPort PortA;
	FDuplexPort PortB;
	REQUIRE(Registry.RegisterEndpoint(1, First) == ETransportStatus::Success);
	REQUIRE(Registry.RegisterEndpoint(2, Second) == ETransportStatus::Success);
	REQUIRE(Registry.Connect(First, Second, Bound, PortA, PortB) == ETransportStatus::Success);
	REQUIRE(Registry.ValidateOwnedRequestBindings({}) == ETransportStatus::Success);
	FRequestProducer Forward;
	FReplyConsumer ForwardReplies;
	FRequestReader ForwardReader;
	FReplyWriter ForwardWriter;
	REQUIRE(Registry.OpenRequestRoles(Bound, First, Forward, ForwardReplies, ForwardReader, ForwardWriter) == ETransportStatus::Success);
	const auto ForwardBinding = ForwardReader.GetBinding();
	auto Foreign = ForwardBinding;
	++Foreign.Pair.Registry;
	const std::array<FRequestBinding, 2> Bindings{Foreign, ForwardBinding};
	REQUIRE(Registry.ValidateOwnedRequestBindings({}) == ETransportStatus::InvalidConfiguration);
	REQUIRE(Registry.ValidateOwnedRequestBindings(std::span{&Foreign, 1}) == ETransportStatus::InvalidConfiguration);
	REQUIRE(Registry.ValidateOwnedRequestBindings(Bindings) == ETransportStatus::Success);
	auto Wrong = ForwardBinding;
	++Wrong.Flow;
	REQUIRE(Registry.ValidateOwnedRequestBindings(std::span{&Wrong, 1}) == ETransportStatus::InvalidConfiguration);
	FRequestProducer Reverse;
	FReplyConsumer ReverseReplies;
	FRequestReader ReverseReader;
	FReplyWriter ReverseWriter;
	REQUIRE(Registry.OpenRequestRoles(Bound, Second, Reverse, ReverseReplies, ReverseReader, ReverseWriter) == ETransportStatus::Success);
	REQUIRE(Registry.ValidateOwnedRequestBindings(Bindings) == ETransportStatus::InvalidConfiguration);
	const std::array<FRequestBinding, 2> Both{ForwardBinding, ReverseReader.GetBinding()};
	REQUIRE(Registry.ValidateOwnedRequestBindings(Both) == ETransportStatus::Success);
	std::barrier Gate(2);
	ETransportStatus Closed = ETransportStatus::InvalidConfiguration;
	std::thread Server([&]
	{
		Gate.arrive_and_wait();
		Closed = ReverseWriter.DrainAndClose(ERequestOutcome::Stopped, 1);
	});
	Gate.arrive_and_wait();
	for (unsigned Index = 0; Index < 1000; ++Index)
	{
		const auto Valid = Registry.ValidateOwnedRequestBindings(Bindings);
		REQUIRE(Valid == ETransportStatus::Success || Valid == ETransportStatus::InvalidConfiguration);
	}
	Server.join();
	REQUIRE(Closed == ETransportStatus::Success && Registry.ValidateOwnedRequestBindings(Bindings) == ETransportStatus::Success);
	REQUIRE(ForwardWriter.DrainAndClose(ERequestOutcome::Stopped, 1) == ETransportStatus::Success);
	REQUIRE(Registry.ValidateOwnedRequestBindings({}) == ETransportStatus::Success);
	Registry.Shutdown();
	REQUIRE(Registry.ValidateOwnedRequestBindings({}) == ETransportStatus::Closed);
	REQUIRE(Registry.Describe(Description) == ETransportStatus::Success && Description.bShutdown && Description.Capacity == Measured);
	return true;
}

bool PrepublicationClose()
{
	FFixture Flow;
	REQUIRE(Flow.Start());
	FSnapshotStore Store;
	REQUIRE(Store.Prepare({3, 8, 4, 4096}) == ETransportStatus::Success);
	REQUIRE(Store.TryPublish(7, 44, Bytes) == ETransportStatus::Success);
	FSnapshotLease Input;
	REQUIRE(Store.TryAcquireLatest(Input) == ETransportStatus::Success);
	FRequestTicket Accepted;
	REQUIRE(Flow.Send(1, Accepted));
	FRequestTicket Ticket{Pair, A, 123, 123, 123};
	const auto Sentinel = Ticket;
	ETransportStatus Submitted = ETransportStatus::Success;
	RequestTestHooks::ArmBeforePublish();
	std::thread Producer([&]
	{
		Submitted = Flow.Producer.TryRequest({2, 0, 77, 9, Bytes}, &Input, Ticket);
	});
	const bool Paused = RequestTestHooks::AwaitBeforePublish(1'000'000);
	bool Drained = false;
	bool OnlyAccepted = false;
	bool QuotaReserved = false;
	if (Paused)
	{
		FSnapshotLease Extra;
		QuotaReserved = Input.TryClone(Extra) == ETransportStatus::LeaseLimit;
		Drained = Flow.Writer.DrainAndClose(ERequestOutcome::Stopped, 3) == ETransportStatus::Success;
		FRequestReply Reply;
		OnlyAccepted = Flow.Replies.TryReceive(Reply) == ETransportStatus::Success
			&& Reply.Metadata.Ticket == Accepted && Reply.Completion.Outcome == ERequestOutcome::Stopped
			&& Flow.Replies.TryReceive(Reply) == ETransportStatus::Closed;
	}
	RequestTestHooks::ReleaseBeforePublish();
	Producer.join();
	REQUIRE(Paused && QuotaReserved && Drained && OnlyAccepted);
	REQUIRE(Submitted == ETransportStatus::Closed && Ticket == Sentinel && Input.GetKey().Revision == 44);
	REQUIRE(FRequestTestAccess::CreditsReturned(Flow.Channel));
	std::array<FSnapshotLease, 3> Available;
	for (auto& Lease : Available)
	{
		REQUIRE(Input.TryClone(Lease) == ETransportStatus::Success);
	}
	return true;
}

bool Allocations()
{
	FFixture Flow;
	REQUIRE(Flow.Start());
	FSnapshotStore Store;
	REQUIRE(Store.Prepare({3, 8, 8, 4096}) == ETransportStatus::Success);
	REQUIRE(Store.TryPublish(1, 1, Bytes) == ETransportStatus::Success);
	FSnapshotLease Input;
	REQUIRE(Store.TryAcquireLatest(Input) == ETransportStatus::Success);
	REQUIRE(AllocationProbe::Calibrate());
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	AllocationProbe::Begin();
	bool Passed = true;
	for (std::uint64_t Sequence = 1; Sequence < 1000; ++Sequence)
	{
		FRequestTicket Ticket;
		FOwnedRequest Owned;
		FRequestReply Reply;
		Passed = Passed && Flow.Send(Sequence, Ticket, &Input) && Flow.Take(Owned);
		auto Credit = Owned.TakeAdmissionCredit();
		FSnapshotLease Backend;
		FSnapshotLease Response;
		Passed = Passed && Owned.CloneSnapshot(Backend) == ETransportStatus::Success
			&& Input.TryClone(Response) == ETransportStatus::Success;
		Passed = Passed && Flow.Writer.Complete(std::move(Owned),
			{Sequence, Sequence, Sequence, ERequestOutcome::Completed, 19}, Bytes, std::move(Response)) == ETransportStatus::Success
			&& Flow.Replies.TryReceive(Reply) == ETransportStatus::Success;
	}
	const auto Allocated = AllocationProbe::End();
	REQUIRE(Passed && Allocated == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	return true;
}
}

int main(int Argc, char** Argv)
{
	using namespace Nexus::AITransport::Tests;
	if (Argc != 2) { return 1; }
	const std::string_view Case = Argv[1];
	const bool Passed = Case == "capacity" ? Capacity() : Case == "cutoffs" ? Cutoffs()
		: Case == "snapshots" ? Snapshots() : Case == "failures" ? Failures()
		: Case == "lifetime" ? Lifetimes() : Case == "races" ? PublicationRaces()
		: Case == "registry" ? Registry() : Case == "rollback" ? Rollback()
		: Case == "channelcutoffs" ? ChannelCutoffs() : Case == "reclaim" ? Reclaim()
		: Case == "clonebank" ? CloneBank() : Case == "clonerollback" ? CloneRollback()
		: Case == "description" ? Descriptions() : Case == "prepublication" ? PrepublicationClose()
		: Case == "allocations" ? Allocations() : false;
	return Passed ? 0 : 1;
}
