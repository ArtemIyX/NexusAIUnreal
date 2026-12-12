#include "AIRuntime/RuntimeInstance.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::AIRuntime::Tests
{
class FRuntimeSmokeStage final : public IRuntimeStage
{
public:
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }

private:
	void ResetForInstance() noexcept override { Value = 0; }
	ERuntimeStatus Execute(FStageContext& Context) noexcept override
	{
		const std::byte Byte = static_cast<std::byte>(++Value);
		return Context.Publish(std::span{&Byte, 1});
	}
	std::uint64_t Value = 0;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuntimeModuleTest, "NexusAI.Runtime.Lifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuntimeModuleTest::RunTest(const FString&)
{
	FRuntimeInstance First;
	FRuntimeInstance Second;
	FRuntimeConfig Config;
	Config.MaxAgents = 0;
	Config.MaxStages = 2;
	FRuntimeOwner FirstOwner;
	FRuntimeOwner SecondOwner;
	const FStageRegistration Stage{{42, 7, 1, 1, 0, EStageWorkClass::Normal}, RuntimeSupport::TryMakeShared<FRuntimeSmokeStage>()};
	if (!TestTrue(TEXT("Both portable instances prepare through the runtime module"),
		First.Prepare({}, std::span{&Stage, 1}) == ERuntimeStatus::Ready && Second.Prepare(Config) == ERuntimeStatus::Ready)
		|| !TestTrue(TEXT("Independent instances acquire owners"), First.Start(FirstOwner) == ERuntimeStatus::Ready
			&& Second.Start(SecondOwner) == ERuntimeStatus::Ready))
	{
		return false;
	}
	TestTrue(TEXT("Portable owner identity rejects foreign tokens"), First.ValidateOwner(SecondOwner) == ERuntimeStatus::StaleOwner
		&& Second.ValidateOwner(FirstOwner) == ERuntimeStatus::StaleOwner);
	FRuntimeObservation Observation;
	TestTrue(TEXT("Spatial-only configuration survives module boundary"), Second.TryObserve(Observation) == ERuntimeStatus::Ready
		&& Observation.Config == Config && Observation.Lifecycle == ERuntimeLifecycle::Running);
	FRuntimeAdvanceResult Advance;
	TestTrue(TEXT("Portable elapsed stepping crosses the runtime module boundary"),
		First.Advance(FirstOwner, 1.0 / 70.0, Advance) == ERuntimeStatus::Ready && Advance.Steps == 1 && Advance.EndTick == 1);
	TestTrue(TEXT("Portable pause freezes clock without a world"), First.Pause(FirstOwner) == ERuntimeStatus::Ready
		&& First.Advance(FirstOwner, 1.0, Advance) == ERuntimeStatus::Ready && Advance.bPaused && Advance.Steps == 0);
	TestTrue(TEXT("Portable integer stepping resumes explicitly"), First.Resume(FirstOwner) == ERuntimeStatus::Ready
		&& First.StepTicks(FirstOwner, 3, Advance) == ERuntimeStatus::Ready && Advance.EndTick == 4);
	std::byte Output{};
	FStagePublication Publication;
	TestTrue(TEXT("Owned portable stage transforms and publishes across the module boundary"),
		First.CopyStagePublication(FirstOwner, 42, std::span{&Output, 1}, Publication) == ERuntimeStatus::Ready
		&& Output == std::byte{4} && Publication.Revision == 4 && Publication.Tick == 4 && Advance.StageFailures == 0);
	TestTrue(TEXT("Portable teardown needs no engine host or tick"), First.Stop() == ERuntimeStatus::Ready
		&& First.Reset() == ERuntimeStatus::Ready && Second.Stop() == ERuntimeStatus::Ready && Second.Reset() == ERuntimeStatus::Ready);
	return true;
}
}
#endif
