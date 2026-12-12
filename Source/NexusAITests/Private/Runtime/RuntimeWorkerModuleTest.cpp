#include "AIRuntime/RuntimeWorker.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::AIRuntime::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuntimeWorkerModuleTest, "NexusAI.Runtime.Worker",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuntimeWorkerModuleTest::RunTest(const FString&)
{
	auto Instance = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	FRuntimeOwner Owner;
	FRuntimeConfig Config;
	Config.MaxAgents = 0;
	if (!TestTrue(TEXT("Portable instance prepares before paused host transfer"), Instance
		&& Instance->Prepare(Config) == ERuntimeStatus::Ready && Instance->Start(Owner) == ERuntimeStatus::Ready
		&& Instance->Pause(Owner) == ERuntimeStatus::Ready))
	{
		return false;
	}
	FRuntimeWorker Worker;
	if (!TestTrue(TEXT("Native portable worker claims paused instance without a world"),
		Worker.Start(Instance, Owner, {false}) == ERuntimeWorkerStatus::Ready))
	{
		return false;
	}
	TestTrue(TEXT("Transfer permanently invalidates old manual ownership"), Instance->ValidateOwner(Owner) == ERuntimeStatus::StaleOwner);
	TestTrue(TEXT("Priority stop and native join need no external client"),
		Worker.RequestStop() == ERuntimeWorkerStatus::Ready && Worker.Join() == ERuntimeWorkerStatus::Ready);
	FRuntimeWorkerObservation Observation;
	TestTrue(TEXT("Joined worker retains claim and stopped readout"), Worker.TryObserve(Observation) == ERuntimeWorkerStatus::Ready
		&& Observation.bJoined && Observation.Runtime.Clock.Tick == 0 && Observation.Runtime.Lifecycle == ERuntimeLifecycle::Stopped
		&& Instance->Start(Owner) == ERuntimeStatus::OwnerConflict);
	TestTrue(TEXT("Explicit release permits new manual ownership"),
		Worker.Reset() == ERuntimeWorkerStatus::Ready && Instance->Start(Owner) == ERuntimeStatus::Ready
		&& Instance->Stop() == ERuntimeStatus::Ready);
	return true;
}
}
#endif
