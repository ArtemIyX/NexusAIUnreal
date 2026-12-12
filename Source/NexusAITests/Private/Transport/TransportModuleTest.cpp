#include "AITransport/SpscChannel.h"
#include "AITransport/EndpointRegistry.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::AITransport::Tests
{
struct FTransportSmokeHeader
{
	std::uint64_t Id = 0;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTransportModuleTest, "NexusAI.Transport.Channel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTransportModuleTest::RunTest(const FString&)
{
	TSpscChannel<FTransportSmokeHeader, 4> Channel;
	FChannelConfig Config;
	Config.Slots = 1;
	Config.MaxPayloadBytes = 4;
	if (!TestTrue(TEXT("Portable typed channel prepares through its module"), Channel.Prepare(Config) == ETransportStatus::Success))
	{
		return false;
	}
	TSpscChannel<FTransportSmokeHeader, 4>::FMessage Message;
	Message.Header.Id = 42;
	Message.PayloadBytes = 1;
	Message.Payload[0] = std::byte{7};
	TestTrue(TEXT("Copied typed value enters bounded channel"), Channel.TryPush(Message) == ETransportStatus::Success
		&& Channel.TryPush(Message) == ETransportStatus::Full);
	Channel.Close();
	TSpscChannel<FTransportSmokeHeader, 4>::FMessage Output;
	TestTrue(TEXT("Close permits draining published bytes without engine progress"), Channel.TryPop(Output) == ETransportStatus::Success
		&& Output.Header.Id == 42 && Output.PayloadBytes == 1 && Output.Payload[0] == std::byte{7});
	return TestTrue(TEXT("Closed channel cannot publish or dequeue additional values"), Channel.TryPush(Message) == ETransportStatus::Closed
		&& Channel.TryPop(Output) == ETransportStatus::Closed);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTransportEndpointModuleTest, "NexusAI.Transport.Endpoint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTransportEndpointModuleTest::RunTest(const FString&)
{
	FEndpointRegistry Registry;
	FEndpointRegistryConfig Config;
	Config.MaxEndpoints = 2;
	Config.MaxActivePairs = 1;
	Config.PairStorageSlots = 1;
	Config.Channel = {1, 4, 16384};
	FEndpointHandle A;
	FEndpointHandle B;
	FPairHandle Pair;
	FDuplexPort First;
	FDuplexPort Second;
	if (!TestTrue(TEXT("Portable registry connects arbitrary external endpoints"), Registry.Prepare(Config) == ETransportStatus::Success
		&& Registry.RegisterEndpoint(11, A) == ETransportStatus::Success && Registry.RegisterEndpoint(22, B) == ETransportStatus::Success
		&& Registry.Connect(A, B, Pair, First, Second) == ETransportStatus::Success))
	{
		return false;
	}
	const std::byte Payload{7};
	FWireMessage Output;
	TestTrue(TEXT("Endpoint ports stamp bound routing without engine roles"), First.Send.TrySend(91, std::span{&Payload, 1}) == ETransportStatus::Success
		&& Second.Receive.TryReceive(Output) == ETransportStatus::Success && Output.Header.Source == A && Output.Header.Destination == B
		&& Output.Header.Schema == 91 && Output.PayloadBytes == 1 && Output.Payload[0] == Payload);
	Registry.Shutdown();
	TestTrue(TEXT("Endpoint shutdown needs no client acknowledgment"), First.Send.TrySend(91, {}) == ETransportStatus::Closed
		&& Second.Receive.TryReceive(Output) == ETransportStatus::Closed);
	First = {};
	Second = {};
	return TestEqual(TEXT("Quiescent endpoint storage is reclaimed"), Registry.ReclaimRetired(), 1U);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTransportSnapshotModuleTest, "NexusAI.Transport.Snapshot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTransportSnapshotModuleTest::RunTest(const FString&)
{
	FSnapshotStore Store;
	const std::array<std::byte, 3> Bytes{{std::byte{1}, std::byte{2}, std::byte{3}}};
	FSnapshotLease Lease;
	if (!TestTrue(TEXT("Portable immutable byte snapshot publishes and leases across module boundary"),
		Store.Prepare({3, 32, 4, 16384}) == ETransportStatus::Success && Store.TryPublish(77, 1, Bytes) == ETransportStatus::Success
		&& Store.TryAcquireLatest(Lease) == ETransportStatus::Success))
	{
		return false;
	}
	Store.Close();
	FSnapshotLease Clone;
	TestTrue(TEXT("Closed snapshot retains exact revision and bytes for existing lease owners"), Lease.GetKey().Revision == 1
		&& Lease.GetSchema() == 77 && Lease.GetBytes().size() == Bytes.size() && Lease.GetBytes()[2] == std::byte{3}
		&& Lease.TryClone(Clone) == ETransportStatus::Success);
	Lease.Reset();
	return TestTrue(TEXT("Cloned snapshot storage remains portable after original lease release"), Clone.IsValid()
		&& Clone.GetBytes()[0] == std::byte{1});
}
}
#endif
