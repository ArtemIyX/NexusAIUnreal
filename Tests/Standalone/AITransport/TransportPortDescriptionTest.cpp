#include "AITransport/EndpointRegistry.h"
#include "TransportAllocationProbe.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"

#include <array>
#include <barrier>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <utility>

namespace
{
using namespace Nexus::AITransport;
using FAllocation = Nexus::RuntimeSupport::FFallibleAllocation;

void Require(bool bPassed, const char* Message)
{
	if (!bPassed)
	{
		std::fprintf(stderr, "Port description failure: %s\n", Message);
		std::exit(1);
	}
}

bool Equal(const FSnapshotConfig& Left, const FSnapshotConfig& Right)
{
	return Left.Slots == Right.Slots && Left.MaxBytes == Right.MaxBytes && Left.MaxLeases == Right.MaxLeases
		&& Left.MaxReservedBytes == Right.MaxReservedBytes;
}

bool Equal(const FRequestLimits& Left, const FRequestLimits& Right)
{
	return Left.MaxOutstanding == Right.MaxOutstanding && Left.RequestQueueSlots == Right.RequestQueueSlots
		&& Left.CancelQueueSlots == Right.CancelQueueSlots && Left.TraceRecords == Right.TraceRecords
		&& Left.MaxRequestBytes == Right.MaxRequestBytes && Left.MaxReplyBytes == Right.MaxReplyBytes
		&& Left.MaxSnapshotBytes == Right.MaxSnapshotBytes && Left.MaxReservedBytes == Right.MaxReservedBytes
		&& Left.InputSnapshotClones == Right.InputSnapshotClones;
}

bool Equal(const FProducerPortDescription& Left, const FProducerPortDescription& Right)
{
	return Left.Pair == Right.Pair && Left.Source == Right.Source && Left.Destination == Right.Destination
		&& Left.PayloadLimit == Right.PayloadLimit && Left.bSnapshotsEnabled == Right.bSnapshotsEnabled
		&& Equal(Left.Snapshots, Right.Snapshots) && Left.QueueSlots == Right.QueueSlots;
}

struct FFixture
{
	FEndpointRegistry Registry;
	FEndpointRegistryConfig Config;
	FEndpointHandle A;
	FEndpointHandle B;
	FEndpointHandle C;
	FPairHandle Pair;
	FDuplexPort PortA;
	FDuplexPort PortB;
	FRequestProducer Producer;
	FReplyConsumer Replies;
	FRequestReader Reader;
	FReplyWriter Writer;

	explicit FFixture(bool bSnapshots = true)
	{
		Config.MaxEndpoints = 3;
		Config.MaxActivePairs = 2;
		Config.PairStorageSlots = 3;
		Config.Channel = {4, 192, 1024 * 1024};
		Config.bEnableSnapshots = bSnapshots;
		Config.Snapshots = {4, 256, 13, 1024 * 1024};
		Config.bEnableRequests = true;
		Config.Requests = {2, 4, 2, 3, 64, 96, 256, 1024 * 1024, 1};
		Require(Registry.Prepare(Config) == ETransportStatus::Success
			&& Registry.RegisterEndpoint(10, A) == ETransportStatus::Success
			&& Registry.RegisterEndpoint(20, B) == ETransportStatus::Success
			&& Registry.RegisterEndpoint(30, C) == ETransportStatus::Success
			&& Registry.Connect(A, B, Pair, PortA, PortB) == ETransportStatus::Success
			&& Registry.OpenRequestRoles(Pair, A, Producer, Replies, Reader, Writer) == ETransportStatus::Success,
			"fixture preparation");
	}
};

void Defaults()
{
	FProducerPort Empty;
	FProducerPortDescription Sentinel{{1, 2, 3}, {4, 5, 6}, {7, 8, 9}, 99, true, {5, 6, 7, 8}};
	Require(Sentinel.QueueSlots == 0, "appended queue capacity defaults without changing aggregate arguments");
	Sentinel.QueueSlots = 77;
	const FProducerPortDescription Previous = Sentinel;
	Require(Empty.Describe(Sentinel) == ETransportStatus::NotPrepared && Equal(Sentinel, Previous),
		"default producer preserves description");
	FSnapshotStore Store;
	FSnapshotConfig Config{5, 6, 7, 8};
	Require(Store.Describe(Config) == ETransportStatus::NotPrepared && Equal(Config, Previous.Snapshots),
		"default snapshot store preserves output");
	FRequestProducer Producer;
	FReplyConsumer Replies;
	Require(Producer.GetBinding() == FRequestBinding{} && Replies.GetBinding() == FRequestBinding{}
		&& Equal(Producer.GetLimits(), FRequestLimits{}) && Equal(Replies.GetLimits(), FRequestLimits{}),
		"default request role descriptions match reader/writer defaults");
	FFixture Fixture;
	FProducerPort Moved(std::move(Fixture.PortA.Send));
	FProducerPortDescription Actual;
	Require(Fixture.PortA.Send.Describe(Sentinel) == ETransportStatus::NotPrepared && Equal(Sentinel, Previous)
		&& Moved.Describe(Actual) == ETransportStatus::Success && Actual.Pair == Fixture.Pair && Actual.QueueSlots == 4,
		"moved producer transfers immutable identity");
	FRequestProducer MovedProducer(std::move(Fixture.Producer));
	FReplyConsumer MovedReplies(std::move(Fixture.Replies));
	Require(Fixture.Producer.GetBinding() == FRequestBinding{} && Fixture.Replies.GetBinding() == FRequestBinding{}
		&& Equal(Fixture.Producer.GetLimits(), FRequestLimits{}) && Equal(Fixture.Replies.GetLimits(), FRequestLimits{})
		&& MovedProducer.GetBinding() == MovedReplies.GetBinding(), "moved request roles describe retained flow");
}

void Binding()
{
	FFixture Fixture;
	FProducerPortDescription Forward;
	FProducerPortDescription Reverse;
	Require(Fixture.PortA.Send.Describe(Forward) == ETransportStatus::Success
		&& Fixture.PortB.Send.Describe(Reverse) == ETransportStatus::Success, "describe both directions");
	const FRequestBinding Binding = Fixture.Producer.GetBinding();
	Require(Forward.Pair == Binding.Pair && Forward.Source == Binding.Requester && Forward.Destination == Binding.Responder
		&& Reverse.Pair == Binding.Pair && Reverse.Source == Binding.Responder && Reverse.Destination == Binding.Requester,
		"actual pair identity and direction distinguish reversed data port");
	Require(Binding.Pair == Fixture.Pair && Binding.Requester == Fixture.A && Binding.Responder == Fixture.B
		&& Binding.Flow != 0 && Fixture.Replies.GetBinding() == Binding && Fixture.Reader.GetBinding() == Binding
		&& Fixture.Writer.GetBinding() == Binding, "all four roles expose same immutable flow");
	Require(Equal(Fixture.Producer.GetLimits(), Fixture.Config.Requests)
		&& Equal(Fixture.Replies.GetLimits(), Fixture.Config.Requests)
		&& Forward.PayloadLimit == Fixture.Config.Channel.MaxPayloadBytes && Forward.bSnapshotsEnabled
		&& Forward.QueueSlots == 4 && Reverse.QueueSlots == 4
		&& Equal(Forward.Snapshots, Fixture.Config.Snapshots), "exact configured capacities");
	FRequestProducer ReverseProducer;
	FReplyConsumer ReverseReplies;
	FRequestReader ReverseReader;
	FReplyWriter ReverseWriter;
	Require(Fixture.Registry.OpenRequestRoles(Fixture.Pair, Fixture.B, ReverseProducer, ReverseReplies,
		ReverseReader, ReverseWriter) == ETransportStatus::Success
		&& ReverseReplies.GetBinding() != Binding && ReverseReplies.GetBinding().Requester == Fixture.B
		&& ReverseReplies.GetBinding() == ReverseProducer.GetBinding(), "genuine opposite flow distinguished");
	FPairHandle OtherPair;
	FDuplexPort OtherA;
	FDuplexPort OtherC;
	Require(Fixture.Registry.Connect(Fixture.A, Fixture.C, OtherPair, OtherA, OtherC) == ETransportStatus::Success,
		"second genuine pair");
	FProducerPortDescription Other;
	Require(OtherA.Send.Describe(Other) == ETransportStatus::Success && Other.Pair == OtherPair
		&& Other.Pair != Forward.Pair && Other.Source == Fixture.A && Other.Destination == Fixture.C,
		"wrong pair with same source distinguishable");
}

void Generations()
{
	FEndpointRegistry Registry;
	FEndpointRegistryConfig Config;
	Config.MaxEndpoints = 2;
	Config.MaxActivePairs = 1;
	Config.PairStorageSlots = 1;
	Config.Channel = {2, 16, 1024 * 1024};
	Require(Registry.Prepare(Config) == ETransportStatus::Success, "single slot preparation");
	FEndpointHandle A;
	FEndpointHandle B;
	FPairHandle First;
	FDuplexPort PortA;
	FDuplexPort PortB;
	Require(Registry.RegisterEndpoint(1, A) == ETransportStatus::Success
		&& Registry.RegisterEndpoint(2, B) == ETransportStatus::Success
		&& Registry.Connect(A, B, First, PortA, PortB) == ETransportStatus::Success, "first generation");
	FProducerPortDescription Old;
	Require(PortA.Send.Describe(Old) == ETransportStatus::Success && Old.Pair == First && !Old.bSnapshotsEnabled && Old.QueueSlots == 2,
		"snapshot-disabled actual pair description");
	Require(Registry.DisconnectPair(First) == ETransportStatus::Success, "retire first generation");
	FProducerPortDescription Closed;
	Require(PortA.Send.Describe(Closed) == ETransportStatus::Success && Equal(Old, Closed),
		"retained closed pair identity remains readable");
	PortA = {};
	PortB = {};
	Require(Registry.ReclaimRetired() == 1, "quiescent reclamation");
	FPairHandle Second;
	Require(Registry.Connect(B, A, Second, PortB, PortA) == ETransportStatus::Success,
		"reuse physical slot in opposite orientation");
	FProducerPortDescription New;
	Require(PortA.Send.Describe(New) == ETransportStatus::Success && New.Pair == Second
		&& New.Pair.Slot == Old.Pair.Slot && New.Pair.Generation != Old.Pair.Generation
		&& New.Source == A && New.Destination == B && New.QueueSlots == 2,
		"reused slot carries new generation and correct direction and capacity");
}

void Snapshots()
{
	FFixture Fixture;
	const std::array<std::byte, 2> Bytes{std::byte{11}, std::byte{12}};
	Require(Fixture.PortA.Send.TryPublishSnapshot(7, 1, Bytes) == ETransportStatus::Success,
		"publish before description");
	FSnapshotLease Lease;
	Require(Fixture.PortB.Receive.TryAcquireSnapshot(Lease) == ETransportStatus::Success, "retain snapshot lease");
	FProducerPortDescription Before;
	Require(Fixture.PortA.Send.Describe(Before) == ETransportStatus::Success, "describe published pool");
	std::barrier Barrier(2);
	std::thread Closer([&] {
		Barrier.arrive_and_wait();
		Fixture.Registry.Shutdown();
	});
	Barrier.arrive_and_wait();
	for (std::size_t Index = 0; Index < 128; ++Index)
	{
		FProducerPortDescription During;
		Require(Fixture.PortA.Send.Describe(During) == ETransportStatus::Success && Equal(During, Before),
			"description overlaps close without mutable observations");
	}
	Closer.join();
	FProducerPortDescription After;
	Require(Fixture.PortA.Send.Describe(After) == ETransportStatus::Success && Equal(After, Before)
		&& Lease.IsValid() && Lease.GetBytes()[0] == Bytes[0] && Lease.GetBytes().size() == Bytes.size()
		&& Fixture.Producer.GetBinding() == Fixture.Replies.GetBinding()
		&& Equal(Fixture.Replies.GetLimits(), Fixture.Config.Requests), "closed descriptions and held lease stable");
	FSnapshotStore Store;
	Require(Store.Prepare(Fixture.Config.Snapshots) == ETransportStatus::Success, "independent snapshot pool");
	Store.Close();
	FSnapshotConfig Description;
	Require(Store.Describe(Description) == ETransportStatus::Success && Equal(Description, Fixture.Config.Snapshots),
		"closed pool configuration remains readable");
}

void Allocations()
{
	Require(Nexus::AITransport::Tests::AllocationProbe::Calibrate(), "ordinary aligned probe calibration");
	FFixture Fixture;
	FChannelCapacity Measured;
	Require(FEndpointRegistry::Measure(Fixture.Config, Measured) == ETransportStatus::Success,
		"measure with pair metadata");
	FEndpointRegistry Candidate;
	const std::size_t BeforePrepare = FAllocation::AllocationAttempts();
	Require(Candidate.Prepare(Fixture.Config) == ETransportStatus::Success
		&& FAllocation::AllocationAttempts() - BeforePrepare == Measured.AllocationCount,
		"descriptions add no preparation allocations");
	FEndpointRegistryDescription Actual;
	Require(Candidate.Describe(Actual) == ETransportStatus::Success
		&& Actual.Capacity.ReservedBytes == Measured.ReservedBytes, "sizeof metadata included in measured storage");
	const std::size_t BeforeHot = FAllocation::AllocationAttempts();
	Nexus::AITransport::Tests::AllocationProbe::Begin();
	for (std::size_t Index = 0; Index < 1024; ++Index)
	{
		FProducerPortDescription Description;
		Require(Fixture.PortA.Send.Describe(Description) == ETransportStatus::Success
			&& Description.Pair == Fixture.Producer.GetBinding().Pair && Description.QueueSlots == 4
			&& Fixture.Producer.GetBinding() == Fixture.Replies.GetBinding()
			&& Equal(Fixture.Producer.GetLimits(), Fixture.Replies.GetLimits()), "hot readonly introspection");
	}
	Require(Nexus::AITransport::Tests::AllocationProbe::End() == 0
		&& BeforeHot == FAllocation::AllocationAttempts(), "zero ordinary aligned and fallible description allocations");
}
}

int main(int Count, char** Arguments)
{
	if (Count != 2) { return 2; }
	if (std::strcmp(Arguments[1], "defaults") == 0) { Defaults(); }
	else if (std::strcmp(Arguments[1], "binding") == 0) { Binding(); }
	else if (std::strcmp(Arguments[1], "generations") == 0) { Generations(); }
	else if (std::strcmp(Arguments[1], "snapshots") == 0) { Snapshots(); }
	else if (std::strcmp(Arguments[1], "allocations") == 0) { Allocations(); }
	else { return 2; }
	return 0;
}
