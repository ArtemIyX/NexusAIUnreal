#include "AIRuntime/RuntimeWorker.h"
#include "AITransport/EndpointRegistry.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::AIRuntime::Tests
{
class FShutdownSmokeStage final : public IRuntimeStage
{
public:
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
	std::uint32_t Stops = 0;
private:
	void ResetForInstance() noexcept override {}
	ERuntimeStatus Execute(FStageContext&) noexcept override { return ERuntimeStatus::Ready; }
	ERuntimeStatus StopForInstance() noexcept override { ++Stops; return ERuntimeStatus::Busy; }
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuntimeShutdownModuleTest, "NexusAI.Runtime.Shutdown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuntimeShutdownModuleTest::RunTest(const FString&)
{
	auto Instance = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	auto Stage = RuntimeSupport::TryMakeShared<FShutdownSmokeStage>();
	auto Registry = RuntimeSupport::TryMakeUnique<AITransport::FEndpointRegistry>();
	FRuntimeConfig Config; Config.MaxAgents = 0;
	AITransport::FEndpointRegistryConfig TransportConfig;
	TransportConfig.MaxEndpoints = 0; TransportConfig.MaxActivePairs = 0; TransportConfig.PairStorageSlots = 0;
	const FStageRegistration Registration{{10, 0, 1, 1, 0, EStageWorkClass::Normal}, Stage};
	FRuntimeOwner Owner;
	if (!TestTrue(TEXT("Portable shutdown fixture prepares and transfers owned registry"), Instance && Stage && Registry
		&& Registry->Prepare(TransportConfig) == AITransport::ETransportStatus::Success
		&& Instance->Prepare(Config, std::span{&Registration, 1}) == ERuntimeStatus::Ready && Instance->Start(Owner) == ERuntimeStatus::Ready
		&& Instance->Pause(Owner) == ERuntimeStatus::Ready
		&& Instance->AdoptEndpointRegistry(Owner, std::move(Registry)) == ERuntimeStatus::Ready && !Registry))
	{
		return false;
	}
	FRuntimeWorker Worker;
	if (!TestTrue(TEXT("Safe hook failure never prevents native stop and join"),
		Worker.Start(Instance, Owner, {false}) == ERuntimeWorkerStatus::Ready
		&& Worker.RequestStop() == ERuntimeWorkerStatus::Ready && Worker.Join() == ERuntimeWorkerStatus::Ready))
	{
		return false;
	}
	FRuntimeWorkerObservation Observation; FStageObservation StageObservation;
	TestTrue(TEXT("Stopped diagnostics preserve exact hook status across module boundaries"),
		Worker.TryObserve(Observation) == ERuntimeWorkerStatus::Ready && Observation.Runtime.Stop.FirstFailure == ERuntimeStatus::Busy
		&& Observation.Runtime.Stop.FailureCount == 1 && Worker.ReadStageObservation(10, StageObservation) == ERuntimeStatus::Ready
		&& StageObservation.LastStopStatus == ERuntimeStatus::Busy && Stage->Stops == 1);
	TestTrue(TEXT("Owned closed ports require fresh preparation rather than reactivation"),
		Worker.Reset() == ERuntimeWorkerStatus::Ready && Instance->Start(Owner) == ERuntimeStatus::InvalidTransition);
	return true;
}
}
#endif
