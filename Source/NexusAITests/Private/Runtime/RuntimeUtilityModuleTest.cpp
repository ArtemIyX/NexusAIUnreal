#include "AIRuntime/RuntimeInstance.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::AIRuntime::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuntimeUtilityModuleTest, "NexusAI.Runtime.Utility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuntimeUtilityModuleTest::RunTest(const FString&)
{
	Utility::FUtilityProfileSettings Settings{.Id = 11, .FallbackOptionId = 99, .LayoutAbi = 1, .LayoutHash = 17};
	const std::array<Utility::FUtilityProfileBucket, 1> Buckets{{{21, 1, 0.0}}};
	const std::array<Utility::FUtilityProfileOption, 1> Options{{{.Id = 99, .BucketId = 21, .HfsmStateId = 502}}};
	Utility::FUtilityRuntimeProfileLease Profile;
	if (!TestTrue(TEXT("Pure Utility cooking crosses its module boundary"),
		!Utility::FUtilityRuntimeProfile::Cook({Settings, {}, Buckets, Options}, Profile)))
	{
		return false;
	}
	FRuntimeInstance Instance;
	FRuntimeConfig Config;
	Config.MaxAgents = 2;
	Config.MaxStages = 1;
	Config.StageBudget = 0;
	Config.Utility.bEnabled = true;
	FRuntimeOwner Owner;
	FAgentRegistrationResult Agent;
	if (!TestTrue(TEXT("Optional Runtime-owned Utility prepares, registers and runs with zero user budget"),
		Instance.Prepare(Config) == ERuntimeStatus::Ready && Instance.Start(Owner) == ERuntimeStatus::Ready
		&& !Instance.RegisterUtilityAgent(Owner, {{41, 1, 1}, 10}, {Profile}, Agent)))
	{
		return false;
	}
	FRuntimeAdvanceResult Advanced;
	FUtilityServiceAgentObservation Observation;
	TestTrue(TEXT("The owned stage evaluates actual Utility choices"),
		Instance.StepTicks(Owner, 1, Advanced) == ERuntimeStatus::Ready && Advanced.FirstFailure == ERuntimeStatus::Ready
		&& Instance.ReadUtilityObservation(Owner, Agent.Handle, Observation) == ERuntimeStatus::Ready
		&& Observation.Agent.Choice.Identity.Option == 99 && Observation.Agent.EvaluationCount == 1
		&& Observation.Agent.Choice.Revision == Profile->GetCooked().GetRevision());
	std::array<FUtilityDecisionRecord, 8> Records;
	std::size_t Count = 0;
	std::array<std::byte, UtilityDecisionBytes> Canonical;
	std::size_t Written = 0;
	TestTrue(TEXT("Copied canonical output excludes the internal handle"),
		Instance.CopyUtilityHistory(Owner, Agent.Handle, Records, Count) == ERuntimeStatus::Ready && Count == 1
		&& EncodeUtilityDecision(Records[0], Canonical, Written) == ERuntimeStatus::Ready && Written == UtilityDecisionBytes);
	TestTrue(TEXT("Stopped history remains readable; removal invalidates the handle"),
		Instance.Stop() == ERuntimeStatus::Ready
		&& Instance.ReadUtilityObservation(Owner, Agent.Handle, Observation) == ERuntimeStatus::Ready
		&& Instance.Start(Owner) == ERuntimeStatus::InvalidTransition
		&& Instance.Prepare(Config) == ERuntimeStatus::Ready && Instance.Start(Owner) == ERuntimeStatus::Ready
		&& Instance.ReadUtilityObservation(Owner, Agent.Handle, Observation) == ERuntimeStatus::StaleAgent);
	TestTrue(TEXT("Portable stage teardown finishes without world access"), Instance.Stop() == ERuntimeStatus::Ready);
	return true;
}
}
#endif
