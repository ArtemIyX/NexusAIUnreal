#include "HfsmTestHost.h"

#include "Misc/AutomationTest.h"

#include <algorithm>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::HFSM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHfsmWaitingTest, "NexusAI.HFSM.Waiting", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

class FHfsmWaitingCases
{
public:
	static void RunEventWake(FAutomationTestBase& Test);
	static void RunPerStepPolling(FAutomationTestBase& Test);

private:
	static bool KeepWaiting(const void* Context, const FHfsmGuardArgs& Args) noexcept;
};

void FHfsmWaitingCases::RunEventWake(FAutomationTestBase& Test)
{
	using FHost = FHfsmTestHost;
	constexpr std::array<FHfsmTransition, 1> Transitions{{
		{FHost::Root, FHost::Other, EHfsmTrigger::Event, FHost::Interrupt},
	}};
	FHfsmProgram Program;
	if (!Test.TestTrue(TEXT("Program prepares"),
			Program.Prepare(FHost::MakeProgram(Transitions)).Error == EHfsmValidationError::None))
	{
		return;
	}
	FHost Host;
	constexpr FHfsmTaskResult Wait{EHfsmTaskStatus::Waiting, FHost::Wake};
	Host.TickResults[FHost::LeafBinding] = Wait;
	Host.TickResults[FHost::SecondLeafBinding] = Wait;
	FHfsmInstance Instance{Program.GetRequiredBindingCount()};
	if (!Test.TestTrue(
			TEXT("Start enters leaf"), FHfsmRuntime::Start(Program, Instance, &Host).ActiveLeaf == FHost::Leaf))
	{
		return;
	}
	Test.TestTrue(
		TEXT("Runnable parent work prevents parking"), FHfsmRuntime::Step(Instance, 0).Status == EHfsmStatus::Running);
	Host.Trace.clear();
	const FHfsmResult Irrelevant = FHfsmRuntime::Step(Instance, FHost::Alternate);
	constexpr std::array<FHfsmTraceEntry, 2> ParentTicks{{
		{FHost::Ticked, FHost::Root, FHost::RootBinding, FHost::Alternate},
		{FHost::Ticked, FHost::Branch, FHost::BranchBinding, FHost::Alternate},
	}};
	Test.TestTrue(TEXT("Irrelevant event ticks parent work and leaves child tasks parked"),
		Irrelevant.Status == EHfsmStatus::Running && std::ranges::equal(Host.Trace, ParentTicks));

	Host.TickResults[FHost::RootBinding] = Wait;
	Host.TickResults[FHost::BranchBinding] = Wait;
	Test.TestTrue(TEXT("When all work waits the instance can park"),
		FHfsmRuntime::Step(Instance, 0).Status == EHfsmStatus::Waiting);
	Test.TestTrue(TEXT("Parked interests include task wakes and parent transitions"),
		Instance.GetParkedEventMask() == (FHost::Wake | FHost::Interrupt));
	Host.Trace.clear();
	Test.TestTrue(TEXT("Unrelated event leaves parked work untouched"),
		FHfsmRuntime::Step(Instance, FHost::Alternate).Status == EHfsmStatus::Waiting && Host.Trace.empty());

	Host.TickResults[FHost::LeafBinding] = {};
	const FHfsmResult Woken = FHfsmRuntime::Step(Instance, FHost::Wake | FHost::Alternate);
	Test.TestTrue(TEXT("Any intersecting bit wakes the task with the full snapshot"),
		Woken.Status == EHfsmStatus::Running && Host.Trace.size() == 4
			&& Host.Trace[2]
				   == FHfsmTraceEntry{FHost::Ticked, FHost::Leaf, FHost::LeafBinding, FHost::Wake | FHost::Alternate});
	Test.TestFalse(TEXT("Runnable instances have no parked event mask"), Instance.GetParkedEventMask().has_value());
	Host.TickResults[FHost::LeafBinding] = Wait;
	Test.TestTrue(TEXT("Woken task can park again"), FHfsmRuntime::Step(Instance, 0).Status == EHfsmStatus::Waiting);
	const FHfsmResult Interrupted = FHfsmRuntime::Step(Instance, FHost::Interrupt);
	Test.TestTrue(TEXT("Waiting tasks do not suppress a parent interrupt"),
		Interrupted.Transition == 0 && Interrupted.ActiveLeaf == FHost::Other);
	Test.TestTrue(TEXT("Interrupted instance stops cleanly"),
		FHfsmRuntime::Stop(Instance).Status == EHfsmStatus::Idle && Host.IsClean());
	Test.TestFalse(TEXT("Stop clears the parked event mask"), Instance.GetParkedEventMask().has_value());
	Host.TickResults = {};
	Test.TestTrue(TEXT("Stopped instance can reuse its initial path"),
		FHfsmRuntime::Start(Program, Instance, &Host).ActiveLeaf == FHost::Leaf);
	Host.Trace.clear();
	Test.TestTrue(TEXT("Old wake masks cannot block callbacks after restart"),
		FHfsmRuntime::Step(Instance, 0).Status == EHfsmStatus::Running && Host.Trace.size() == 4);
	Test.TestTrue(TEXT("Reused instance stops cleanly"),
		FHfsmRuntime::Stop(Instance).Status == EHfsmStatus::Idle && Host.IsClean());
}

bool FHfsmWaitingCases::KeepWaiting(const void*, const FHfsmGuardArgs&) noexcept
{
	return false;
}

void FHfsmWaitingCases::RunPerStepPolling(FAutomationTestBase& Test)
{
	using FHost = FHfsmTestHost;
	constexpr std::array<FHfsmTransition, 1> Transitions{{
		{FHost::Root, FHost::Other, EHfsmTrigger::PerStep, 0, 0},
	}};
	constexpr std::array<FHfsmGuard, 1> Guards{KeepWaiting};
	FHfsmProgram Program;
	if (!Test.TestTrue(TEXT("Program prepares"),
			Program.Prepare(FHost::MakeProgram(Transitions, Guards)).Error == EHfsmValidationError::None))
	{
		return;
	}
	FHost Host;
	Host.TickResults.fill({EHfsmTaskStatus::Waiting, FHost::Wake});
	FHfsmInstance Instance{Program.GetRequiredBindingCount()};
	Test.TestTrue(TEXT("Start enters leaf"), FHfsmRuntime::Start(Program, Instance, &Host).ActiveLeaf == FHost::Leaf);
	Test.TestTrue(TEXT("A per-step candidate keeps the waiting instance scheduled even with a false guard"),
		FHfsmRuntime::Step(Instance, 0).Status == EHfsmStatus::Running);
	Test.TestTrue(TEXT("Polling instance stops cleanly"),
		FHfsmRuntime::Stop(Instance).Status == EHfsmStatus::Idle && Host.IsClean());
}

bool FHfsmWaitingTest::RunTest(const FString&)
{
	FHfsmWaitingCases::RunEventWake(*this);
	FHfsmWaitingCases::RunPerStepPolling(*this);
	return true;
}
}

#endif
