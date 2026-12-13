#include "AITransport/RequestPorts.h"
#include "TransportAllocationProbe.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"

#include <atomic>
#include <barrier>
#include <cstdio>
#include <string_view>
#include <thread>
#include <utility>

namespace Nexus::AITransport::Tests
{
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #__VA_ARGS__); return false; } } while (false)
constexpr FPairHandle Pair{41, 5, 0};
constexpr FEndpointHandle Client{41, 11, 1}, Server{41, 22, 2};
FRequestLimits Limits() noexcept
{
	FRequestLimits Value;
	Value.MaxOutstanding = 2; Value.RequestQueueSlots = 2; Value.CancelQueueSlots = 2;
	Value.TraceRecords = 0;
	return Value;
}
struct FFixture
{
	FRequestChannel Channel;
	FRequestProducer Producer;
	FReplyConsumer Replies;
	FRequestReader Reader;
	FReplyWriter Writer;
	bool Prepare() noexcept
	{
		return Channel.Prepare(Limits(), Pair, Client, Server) == ETransportStatus::Success
			&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == ETransportStatus::Success;
	}
	bool RoundTrip() noexcept
	{
		FRequestTicket Ticket; FRequestCutoff Cutoff; FOwnedRequest Owned; FRequestReply Reply;
		return Producer.TryRequest({1, 0, 7, 9, {}}, nullptr, Ticket) == ETransportStatus::Success
			&& Reader.CaptureCutoff(Cutoff) == ETransportStatus::Success
			&& Reader.TryTakeThrough(Cutoff, Owned) == ETransportStatus::Success
			&& Writer.Complete(std::move(Owned), {1, 1, 1, ERequestOutcome::Completed, 19}, {}) == ETransportStatus::Success
			&& Replies.TryReceive(Reply) == ETransportStatus::Success;
	}
};
bool History() noexcept
{
	FRequestProducer Empty;
	REQUIRE(!Empty.HasIssuedRequests() && Empty.IsClosed());
	FFixture Fixture;
	REQUIRE(Fixture.Prepare() && !Fixture.Producer.HasIssuedRequests() && !Fixture.Producer.IsClosed());
	FRequestProducer Moved(std::move(Fixture.Producer));
	REQUIRE(!Fixture.Producer.HasIssuedRequests() && Fixture.Producer.IsClosed()
		&& !Moved.HasIssuedRequests() && !Moved.IsClosed());
	Fixture.Producer = std::move(Moved);
	REQUIRE(Fixture.RoundTrip() && Fixture.Producer.HasIssuedRequests() && !Fixture.Producer.IsClosed());
	Moved = std::move(Fixture.Producer);
	REQUIRE(Moved.HasIssuedRequests() && !Moved.IsClosed()
		&& !Fixture.Producer.HasIssuedRequests() && Fixture.Producer.IsClosed());
	Fixture.Producer = std::move(Moved);
	Fixture.Producer = {}; Fixture.Replies = {}; Fixture.Reader = {}; Fixture.Writer = {};
	REQUIRE(Fixture.Channel.ResetQuiescent() == ETransportStatus::Success && Fixture.Prepare()
		&& !Fixture.Producer.HasIssuedRequests() && !Fixture.Producer.IsClosed());
	return true;
}
bool Closed() noexcept
{
	FFixture ClientClosed, ServerClosed, ChannelClosed;
	REQUIRE(ClientClosed.Prepare() && ServerClosed.Prepare() && ChannelClosed.Prepare());
	ClientClosed.Producer.RequestClose();
	REQUIRE(ClientClosed.Producer.IsClosed() && !ClientClosed.Producer.HasIssuedRequests());
	ChannelClosed.Channel.RequestClose();
	REQUIRE(ChannelClosed.Producer.IsClosed() && !ChannelClosed.Producer.HasIssuedRequests());
	REQUIRE(ServerClosed.RoundTrip());
	std::barrier Start(2);
	std::atomic_bool Finished{false};
	ETransportStatus Status = ETransportStatus::NotPrepared;
	std::jthread Backend([&]
	{
		Start.arrive_and_wait();
		Status = ServerClosed.Writer.DrainAndClose(ERequestOutcome::Stopped, 2);
		Finished.store(true, std::memory_order_release);
	});
	Start.arrive_and_wait();
	while (!Finished.load(std::memory_order_acquire))
	{
		static_cast<void>(ServerClosed.Producer.IsClosed());
		static_cast<void>(ServerClosed.Producer.HasIssuedRequests());
	}
	Backend.join();
	REQUIRE(Status == ETransportStatus::Success && ServerClosed.Producer.IsClosed()
		&& ServerClosed.Producer.HasIssuedRequests());
	FRequestProducer Moved(std::move(ServerClosed.Producer));
	REQUIRE(Moved.IsClosed() && Moved.HasIssuedRequests() && ServerClosed.Producer.IsClosed());
	return true;
}
bool Failures() noexcept
{
	FFixture Fixture;
	REQUIRE(Fixture.Prepare());
	FRequestTicket Ticket{Pair, Client, 123, 123, 123};
	const auto Saved = Ticket;
	REQUIRE(Fixture.Producer.TryRequest({0, 0, 7, 9, {}}, nullptr, Ticket) == ETransportStatus::InvalidPayload
		&& Ticket == Saved && !Fixture.Producer.HasIssuedRequests() && !Fixture.Producer.IsClosed());
	FSnapshotStore Store;
	REQUIRE(Store.Prepare({3, 8, 4, 4096}) == ETransportStatus::Success
		&& Store.TryPublish(1, 1, {}) == ETransportStatus::Success);
	FSnapshotLease Source, External;
	REQUIRE(Store.TryAcquireLatest(Source) == ETransportStatus::Success
		&& Source.TryClone(External) == ETransportStatus::Success);
	REQUIRE(Fixture.Producer.TryRequest({1, 0, 7, 9, {}}, &Source, Ticket) == ETransportStatus::LeaseLimit
		&& Ticket == Saved && Fixture.Producer.HasIssuedRequests() && !Fixture.Producer.IsClosed());
	REQUIRE(Fixture.RoundTrip());
	Fixture.Producer.RequestClose();
	REQUIRE(Fixture.Producer.TryRequest({2, 0, 7, 9, {}}, nullptr, Ticket) == ETransportStatus::Closed
		&& Fixture.Producer.IsClosed() && Fixture.Producer.HasIssuedRequests());
	FFixture Fresh;
	REQUIRE(Fresh.Channel.Prepare(Limits(), Pair, Client, Server) == ETransportStatus::Success);
	{
		const RuntimeSupport::FAllocationFailureScope Failure(0);
		REQUIRE(Fresh.Channel.Prepare(Limits(), Pair, Client, Server) == ETransportStatus::AllocationFailure);
	}
	REQUIRE(Fresh.Channel.OpenRoles(Fresh.Producer, Fresh.Replies, Fresh.Reader, Fresh.Writer) == ETransportStatus::Success
		&& !Fresh.Producer.HasIssuedRequests() && !Fresh.Producer.IsClosed() && Fresh.RoundTrip());
	return true;
}
bool Allocations() noexcept
{
	FFixture Fresh, Used;
	REQUIRE(Fresh.Prepare() && Used.Prepare() && Used.RoundTrip() && AllocationProbe::Calibrate());
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	AllocationProbe::Begin();
	bool Passed = true;
	for (unsigned Index = 0; Index < 1000; ++Index)
	{
		Passed = Passed && !Fresh.Producer.HasIssuedRequests() && !Fresh.Producer.IsClosed()
			&& Used.Producer.HasIssuedRequests() && !Used.Producer.IsClosed();
	}
	const auto Allocated = AllocationProbe::End();
	REQUIRE(Passed && Allocated == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	std::puts("request producer metadata: ordinary/aligned/fallible hot allocations=0");
	return true;
}
}

int main(int Argc, char** Argv)
{
	using namespace Nexus::AITransport::Tests;
	if (Argc != 2) { return 2; }
	const std::string_view Case = Argv[1];
	return (Case == "history" ? History() : Case == "closed" ? Closed()
		: Case == "failures" ? Failures() : Case == "allocations" ? Allocations() : false) ? 0 : 1;
}
