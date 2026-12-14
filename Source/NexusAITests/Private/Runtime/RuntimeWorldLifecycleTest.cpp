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
	auto FirstClient = First.GetSubsystem()->GetClientSession();
	auto SecondClient = Second.GetSubsystem()->GetClientSession();
	Utility::FUtilityClientToken OldToken;
	FUtilityCaptureArtifact Capture;
	if (!TestTrue(TEXT("Session receives a real owned Utility capture"), CaptureRuntimeClient(FirstClient, OldToken, Capture)))
	{
		return false;
	}
	std::size_t Bytes = 0;
	std::size_t Written = 0;
	RuntimeSupport::FBuffer<std::byte> Encoded;
	if (!TestTrue(TEXT("Owned capture becomes self-contained canonical bytes"),
		!FUtilityCaptureCodec::Measure(Capture, Bytes) && Encoded.TryResize(Bytes)
		&& !FUtilityCaptureCodec::Write(Capture, Encoded, Written) && Written == Bytes))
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
	TestTrue(TEXT("Other world advances while the first remains paused"),
		ProveRuntimeProgressDuringStall(SecondHost, Before, After));
	FRuntimeWorkerObservation StillPaused;
	TestTrue(TEXT("Paused world clock remains frozen"), ObserveRuntimeHost(FirstHost, StillPaused, true)
		&& StillPaused.Runtime.Clock.Tick == Paused.Runtime.Clock.Tick);
	First.Stop();
	FRuntimeWorkerObservation Joined;
	TestTrue(TEXT("Paused teardown retains joined readout and owned capture"),
		ObserveRuntimeHost(FirstHost, Joined) && Joined.bJoined
		&& Joined.Runtime.Lifecycle == ERuntimeLifecycle::Stopped && Capture.DecisionInputs.Profile);
	TestTrue(TEXT("Old session closes locally without waiting for Remove acknowledgement"),
		FirstClient->TryWake(OldToken).Status == Utility::EUtilityClientStatus::Closed);
	TestTrue(TEXT("Peer still advances after destruction"), ProveRuntimeProgressDuringStall(SecondHost, Before, After));
	if (!TestTrue(TEXT("Fresh world starts"), First.Start()))
	{
		return false;
	}
	auto Replacement = First.GetSubsystem()->GetClientSession();
	Utility::FUtilityClientMirror Sentinel;
	TestTrue(TEXT("Local session identity rejects the previous lifetime token"),
		Replacement->ReadMirror(OldToken, Sentinel).Status == Utility::EUtilityClientStatus::StaleToken);
	First.Stop();
	Second.Stop();
	TestTrue(TEXT("Last retained host/session/capture release runs off the game thread"),
		ReleaseRuntimeHandlesOffGameThread(FirstHost, FirstClient, Capture));
	FUtilityCaptureArtifact Decoded;
	TestTrue(TEXT("Canonical capture decodes after world, catalog and original profile release"),
		!FUtilityCaptureCodec::LoadScalar(Encoded, Decoded) && Decoded.DecisionInputs.Profile
		&& Decoded.DecisionInputs.Tick == Decoded.PostDecision.Observation.LastEvaluation);
	return true;
}
}
#endif
