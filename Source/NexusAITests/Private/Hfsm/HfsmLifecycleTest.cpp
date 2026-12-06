#include "HfsmTestHost.h"

#include "Misc/AutomationTest.h"

#include <algorithm>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::HFSM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHfsmLifecycleTest, "NexusAI.HFSM.Lifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHfsmLifecycleTest::RunTest(const FString&)
{
	using FHost = FHfsmTestHost;
	FHfsmProgram Program;
	std::array<FHfsmState, FHost::StateCount> AuthoredStates = FHost::States;
	FHfsmProgramDefinition Definition = FHost::MakeProgram();
	Definition.States = AuthoredStates;
	if (!TestTrue(TEXT("Program prepares"), Program.Prepare(Definition).Error == EHfsmValidationError::None))
	{
		return false;
	}
	AuthoredStates[FHost::Root].InitialChild = FHost::Other;

	FHost Host;
	FHfsmInstance Instance{Program.GetRequiredBindingCount()};
	TestTrue(TEXT("Idle step makes no changes"),
		FHfsmRuntime::Step(Instance, FHost::Wake).Status == EHfsmStatus::Idle && Host.Trace.empty());
	const FHfsmResult Start = FHfsmRuntime::Start(Program, Instance, &Host);
	constexpr std::array<FHfsmStateId, 3> Path{FHost::Root, FHost::Branch, FHost::Leaf};
	TestTrue(TEXT("Start follows the prepared initial path"),
		Start.Status == EHfsmStatus::Running && Start.ActiveLeaf == FHost::Leaf
			&& std::ranges::equal(Instance.GetActivePath(), Path));
	const std::size_t EnterCount = Host.Trace.size();
	TestTrue(TEXT("Starting twice leaves the active path and callbacks untouched"),
		FHfsmRuntime::Start(Program, Instance, &Host).Status == EHfsmStatus::AlreadyRunning
			&& std::ranges::equal(Instance.GetActivePath(), Path) && Host.Trace.size() == EnterCount);
	TestTrue(TEXT("Invalid stop reason leaves the active path and callbacks untouched"),
		FHfsmRuntime::Stop(Instance, static_cast<EHfsmExitReason>(0xff)).Status == EHfsmStatus::InvalidStopReason
			&& std::ranges::equal(Instance.GetActivePath(), Path) && Host.Trace.size() == EnterCount);

	Host.TickResults[FHost::LeafBinding] = {EHfsmTaskStatus::Succeeded};
	Host.TickResults[FHost::SecondLeafBinding] = {EHfsmTaskStatus::Waiting, FHost::Wake};
	const FHfsmResult Step = FHfsmRuntime::Step(Instance, 0);
	TestTrue(TEXT("Different slots of one implementation maintain independent statuses"),
		Step.Status == EHfsmStatus::Running
			&& Instance.GetTaskStatuses()[FHost::LeafBinding] == EHfsmTaskStatus::Succeeded
			&& Instance.GetTaskStatuses()[FHost::SecondLeafBinding] == EHfsmTaskStatus::Waiting);

	const FHfsmResult Stop = FHfsmRuntime::Stop(Instance, EHfsmExitReason::Interrupted);
	TestTrue(TEXT("Stop clears the active path"), Stop.Status == EHfsmStatus::Idle && Instance.GetActivePath().empty());
	constexpr EHfsmExitReason Reason = EHfsmExitReason::Interrupted;
	constexpr std::array<FHfsmTraceEntry, 12> Expected{{
		{FHost::Entered, FHost::Root, FHost::RootBinding},
		{FHost::Entered, FHost::Branch, FHost::BranchBinding},
		{FHost::Entered, FHost::Leaf, FHost::LeafBinding},
		{FHost::Entered, FHost::Leaf, FHost::SecondLeafBinding},
		{FHost::Ticked, FHost::Root, FHost::RootBinding},
		{FHost::Ticked, FHost::Branch, FHost::BranchBinding},
		{FHost::Ticked, FHost::Leaf, FHost::LeafBinding},
		{FHost::Ticked, FHost::Leaf, FHost::SecondLeafBinding},
		{FHost::Exited, FHost::Leaf, FHost::SecondLeafBinding, 0, Reason},
		{FHost::Exited, FHost::Leaf, FHost::LeafBinding, 0, Reason},
		{FHost::Exited, FHost::Branch, FHost::BranchBinding, 0, Reason},
		{FHost::Exited, FHost::Root, FHost::RootBinding, 0, Reason},
	}};
	TestTrue(TEXT("Exact enter, tick and reverse exit order"), std::ranges::equal(Host.Trace, Expected));
	TestTrue(TEXT("Stop is idempotent and all resources are released"),
		FHfsmRuntime::Stop(Instance).Status == EHfsmStatus::Idle && Host.IsClean()
			&& Host.Trace.size() == Expected.size());

	Host.Trace.clear();
	Host.TickResults = {};
	TestTrue(TEXT("A stopped instance can start again"),
		FHfsmRuntime::Start(Program, Instance, &Host).ActiveLeaf == FHost::Leaf
			&& Instance.GetTaskStatuses()[FHost::LeafBinding] == EHfsmTaskStatus::Running
			&& Instance.GetTaskStatuses()[FHost::SecondLeafBinding] == EHfsmTaskStatus::Running);
	TestTrue(TEXT("Reused instance stops cleanly"),
		FHfsmRuntime::Stop(Instance).Status == EHfsmStatus::Idle && Host.IsClean());
	return true;
}
}

#endif
