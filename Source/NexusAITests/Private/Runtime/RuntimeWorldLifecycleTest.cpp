#include "RuntimeWorldFixture.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::AIRuntime::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuntimeWorldStallTest, "NexusAI.Runtime.Unreal.WorldStall",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuntimeWorldStallTest::RunTest(const FString&)
{
	FRuntimeWorldFixture Fixture;
	if (!TestTrue(TEXT("Lifecycle-only world owner starts its independent host"), Fixture.Start()))
	{
		return false;
	}
	auto Host = Fixture.GetSubsystem()->GetHostHandle();
	std::uint64_t Before = 0;
	std::uint64_t After = 0;
	const bool bAdvanced = TestTrue(TEXT("AI advances strictly after the stall handshake while game thread is blocked"),
		ProveRuntimeProgressDuringStall(Host, Before, After) && After > Before);
	Fixture.Stop();
	FRuntimeWorkerObservation Observation;
	return TestTrue(TEXT("World teardown joins its host without any world-driven simulation step"),
		ObserveRuntimeHost(Host, Observation) && Observation.bJoined
		&& Observation.Runtime.Lifecycle == ERuntimeLifecycle::Stopped) && bAdvanced;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuntimeWorldLifetimeTest, "NexusAI.Runtime.Unreal.WorldLifetime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuntimeWorldLifetimeTest::RunTest(const FString&)
{
	FRuntimeWorldFixture First;
	FRuntimeWorldFixture Second;
	if (!TestTrue(TEXT("Two worlds own independent portable workers"), First.Start() && Second.Start()))
	{
		return false;
	}
	auto FirstHost = First.GetSubsystem()->GetHostHandle();
	auto SecondHost = Second.GetSubsystem()->GetHostHandle();
	auto FirstClient = First.GetSubsystem()->GetClientEndpoint();
	auto SecondClient = Second.GetSubsystem()->GetClientEndpoint();
	const AITransport::FRequestBinding OldBinding = FirstClient->Requests.GetBinding();
	const std::array<std::byte, 3> Bytes{std::byte{3}, std::byte{7}, std::byte{11}};
	AITransport::FSnapshotLease Lease;
	if (!TestTrue(TEXT("External client publishes and retains copied immutable bytes"),
		FirstClient->Data.Send.TryPublishSnapshot(9, 1, Bytes) == AITransport::ETransportStatus::Success
		&& FirstClient->Data.Send.TryAcquirePublishedSnapshot(Lease) == AITransport::ETransportStatus::Success))
	{
		return false;
	}
	FRuntimeWorkerObservation Paused;
	if (!TestTrue(TEXT("One world pauses independently"),
		FirstHost->RequestPause() == ERuntimeWorkerStatus::Ready && ObserveRuntimeHost(FirstHost, Paused, true)))
	{
		return false;
	}
	std::uint64_t Before = 0;
	std::uint64_t After = 0;
	if (!TestTrue(TEXT("Other world advances while the first world remains paused"),
		ProveRuntimeProgressDuringStall(SecondHost, Before, After)))
	{
		return false;
	}
	FRuntimeWorkerObservation StillPaused;
	TestTrue(TEXT("Paused world clock remains frozen"), ObserveRuntimeHost(FirstHost, StillPaused, true)
		&& StillPaused.Runtime.Clock.Tick == Paused.Runtime.Clock.Tick);
	First.Stop();
	FRuntimeWorkerObservation Joined;
	if (!TestTrue(TEXT("Destroying paused world preserves retained joined readout and snapshot"),
		ObserveRuntimeHost(FirstHost, Joined) && Joined.bJoined
		&& Joined.Runtime.Lifecycle == ERuntimeLifecycle::Stopped
		&& Lease.IsValid() && Lease.GetKey().Revision == 1 && Lease.GetBytes()[2] == Bytes[2]))
	{
		return false;
	}
	AITransport::FRequestTicket Ticket;
	TestTrue(TEXT("Old request, event and snapshot publication ports close permanently"),
		FirstClient->Requests.TryRequest({1, 0, 77, 9, Bytes}, nullptr, Ticket) == AITransport::ETransportStatus::Closed
		&& FirstClient->Data.Send.TrySend(9, Bytes) == AITransport::ETransportStatus::Closed
		&& FirstClient->Data.Send.TryPublishSnapshot(9, 2, Bytes) == AITransport::ETransportStatus::Closed);
	TestTrue(TEXT("Remaining world still advances after peer destruction"),
		ProveRuntimeProgressDuringStall(SecondHost, Before, After));
	if (!TestTrue(TEXT("A fresh world starts with a new endpoint generation"), First.Start()))
	{
		return false;
	}
	auto Replacement = First.GetSubsystem()->GetClientEndpoint();
	TestTrue(TEXT("Old endpoint cannot alias the replacement flow"),
		Replacement->Requests.GetBinding().Pair.Registry != OldBinding.Pair.Registry
		&& FirstClient->Requests.TryRequest({2, 0, 77, 9, Bytes}, nullptr, Ticket) == AITransport::ETransportStatus::Closed);
	First.Stop();
	Second.Stop();
	TestTrue(TEXT("Last retained host/client/lease release runs on another management thread"),
		ReleaseRuntimeHandlesOffGameThread(FirstHost, FirstClient, Lease));
	return true;
}
}
#endif
