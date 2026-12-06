#include "HfsmTestHost.h"

#include "Misc/AutomationTest.h"

#include <algorithm>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::HFSM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHfsmCompletionTest, "NexusAI.HFSM.Completion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

class FHfsmCompletionCases
{
public:
	static void RunPolicy(FAutomationTestBase& Test, EHfsmCompletionPolicy Policy);
	static void RunSignalExpiration(FAutomationTestBase& Test);
	static void RunMultipleSignals(FAutomationTestBase& Test);

private:
	static bool FilterCompletingState(const void* Context, const FHfsmGuardArgs& Args) noexcept;
	static bool AllowLeafCompletion(const void* Context, const FHfsmGuardArgs& Args) noexcept;
};

bool FHfsmCompletionCases::AllowLeafCompletion(const void* Context, const FHfsmGuardArgs& Args) noexcept
{
	const FHfsmTestHost& Host = *static_cast<const FHfsmTestHost*>(Context);
	return Host.bAllowsCompletion && Args.Source == FHfsmTestHost::Branch
		&& Args.CompletingState == FHfsmTestHost::Leaf;
}

void FHfsmCompletionCases::RunPolicy(FAutomationTestBase& Test, const EHfsmCompletionPolicy Policy)
{
	using FHost = FHfsmTestHost;
	constexpr FHfsmPriority SuccessPriority = 5;
	constexpr std::array<FHfsmTransition, 2> Transitions{{
		{FHost::Branch, FHost::Other, EHfsmTrigger::Success, 0, 0, SuccessPriority},
		{FHost::Branch, FHost::Other, EHfsmTrigger::Failure, 0, 0},
	}};
	constexpr std::array<FHfsmGuard, 1> Guards{AllowLeafCompletion};
	std::array<FHfsmState, FHost::StateCount> States = FHost::States;
	States[FHost::Root].BindingCount = 2;
	States[FHost::Branch].BindingCount = 0;
	States[FHost::Leaf].Completion = Policy;

	FHfsmProgramDefinition Definition = FHost::MakeProgram(Transitions, Guards);
	Definition.States = States;
	FHfsmProgram Program;
	if (!Test.TestTrue(
			TEXT("Taskless composite is valid"), Program.Prepare(Definition).Error == EHfsmValidationError::None))
	{
		return;
	}
	FHost Host;
	Host.bAllowsCompletion = true;
	Host.TickResults[FHost::LeafBinding] = {EHfsmTaskStatus::Succeeded};
	FHfsmInstance Instance{Program.GetRequiredBindingCount()};
	if (!Test.TestTrue(
			TEXT("Start enters leaf"), FHfsmRuntime::Start(Program, Instance, &Host).ActiveLeaf == FHost::Leaf))
	{
		return;
	}
	const FHfsmResult First = FHfsmRuntime::Step(Instance, 0);
	Test.TestTrue(TEXT("Completion does not transition within its own tick"),
		First.Transition == FHfsmLimits::InvalidId && First.ActiveLeaf == FHost::Leaf);

	if (Policy == EHfsmCompletionPolicy::All)
	{
		const FHfsmResult Incomplete = FHfsmRuntime::Step(Instance, 0);
		Test.TestTrue(TEXT("All waits for each task"), Incomplete.Transition == FHfsmLimits::InvalidId);
		const FHfsmTraceEntry Tick{FHost::Ticked, FHost::Leaf, FHost::LeafBinding};
		Test.TestTrue(TEXT("Terminal task ticks only once"), std::ranges::count(Host.Trace, Tick) == 1);

		Host.TickResults[FHost::SecondLeafBinding] = {EHfsmTaskStatus::Succeeded};
		Test.TestTrue(TEXT("Last success is still deferred to the next step"),
			FHfsmRuntime::Step(Instance, 0).Transition == FHfsmLimits::InvalidId);
	}
	const FHfsmResult Completed = FHfsmRuntime::Step(Instance, 0);
	Test.TestTrue(TEXT("Completion bubbles to the taskless composite on the next step"),
		Completed.Transition == 0 && Completed.ActiveLeaf == FHost::Other && Completed.CompletingState == FHost::Leaf);
	Test.TestTrue(TEXT("Stop after success cleans up"),
		FHfsmRuntime::Stop(Instance).Status == EHfsmStatus::Idle && Host.IsClean());

	Host.TickResults[FHost::SecondLeafBinding] = {EHfsmTaskStatus::Failed};
	Test.TestTrue(TEXT("Restart enters leaf"), FHfsmRuntime::Start(Program, Instance, &Host).ActiveLeaf == FHost::Leaf);
	Test.TestTrue(TEXT("Simultaneous success and failure are deferred"),
		FHfsmRuntime::Step(Instance, 0).Transition == FHfsmLimits::InvalidId);
	const FHfsmResult Failed = FHfsmRuntime::Step(Instance, 0);
	Test.TestTrue(TEXT("Failure beats simultaneous success regardless of transition priorities"),
		Failed.Transition == 1 && Failed.ActiveLeaf == FHost::Other && Failed.CompletingState == FHost::Leaf);
	Test.TestTrue(TEXT("Stop after failure cleans up"),
		FHfsmRuntime::Stop(Instance).Status == EHfsmStatus::Idle && Host.IsClean());
}

void FHfsmCompletionCases::RunSignalExpiration(FAutomationTestBase& Test)
{
	using FHost = FHfsmTestHost;
	constexpr std::array<FHfsmTransition, 2> Transitions{{
		{FHost::Branch, FHost::Other, EHfsmTrigger::Success, 0, 0},
		{FHost::Leaf, FHost::Leaf, EHfsmTrigger::Event, FHost::Wake},
	}};
	constexpr std::array<FHfsmGuard, 1> Guards{AllowLeafCompletion};
	FHfsmProgram Program;
	if (!Test.TestTrue(TEXT("Program prepares"),
			Program.Prepare(FHost::MakeProgram(Transitions, Guards)).Error == EHfsmValidationError::None))
	{
		return;
	}
	FHost Host;
	Host.TickResults[FHost::LeafBinding] = {EHfsmTaskStatus::Succeeded};
	Host.TickResults[FHost::SecondLeafBinding] = {EHfsmTaskStatus::Succeeded};
	FHfsmInstance Instance{Program.GetRequiredBindingCount()};
	Test.TestTrue(TEXT("Start enters leaf"), FHfsmRuntime::Start(Program, Instance, &Host).ActiveLeaf == FHost::Leaf);
	Test.TestTrue(TEXT("First step creates pending completion"),
		FHfsmRuntime::Step(Instance, 0).Transition == FHfsmLimits::InvalidId);
	Test.TestTrue(TEXT("False guard leaves the activated state entered"),
		FHfsmRuntime::Step(Instance, 0).ActiveLeaf == FHost::Leaf);
	Host.bAllowsCompletion = true;
	Test.TestTrue(TEXT("Unhandled signal expires after one selection pass"),
		FHfsmRuntime::Step(Instance, 0).Transition == FHfsmLimits::InvalidId);
	Test.TestTrue(
		TEXT("Self transition reactivates completed tasks"), FHfsmRuntime::Step(Instance, FHost::Wake).Transition == 1);
	Test.TestTrue(TEXT("Re-entry resets the stored outcome and allows another signal"),
		FHfsmRuntime::Step(Instance, 0).Transition == 0);
	Test.TestTrue(TEXT("Completion instance stops cleanly"),
		FHfsmRuntime::Stop(Instance).Status == EHfsmStatus::Idle && Host.IsClean());
}

bool FHfsmCompletionCases::FilterCompletingState(const void* Context, const FHfsmGuardArgs& Args) noexcept
{
	const FHfsmTestHost& Host = *static_cast<const FHfsmTestHost*>(Context);
	return !Host.bAllowsCompletion || Args.CompletingState == FHfsmTestHost::Leaf;
}

void FHfsmCompletionCases::RunMultipleSignals(FAutomationTestBase& Test)
{
	using FHost = FHfsmTestHost;
	constexpr std::array<FHfsmTransition, 1> Transitions{{
		{FHost::Root, FHost::Other, EHfsmTrigger::Success, 0, 0},
	}};
	constexpr std::array<FHfsmGuard, 1> Guards{FilterCompletingState};
	FHfsmProgram Program;
	if (!Test.TestTrue(TEXT("Program prepares"),
			Program.Prepare(FHost::MakeProgram(Transitions, Guards)).Error == EHfsmValidationError::None))
	{
		return;
	}
	FHost Host;
	Host.TickResults.fill({EHfsmTaskStatus::Succeeded});
	FHfsmInstance Instance{Program.GetRequiredBindingCount()};
	for (const FHfsmStateId Expected : {FHost::Root, FHost::Leaf})
	{
		Host.bAllowsCompletion = (Expected == FHost::Leaf);
		Test.TestTrue(
			TEXT("Start enters leaf"), FHfsmRuntime::Start(Program, Instance, &Host).ActiveLeaf == FHost::Leaf);
		Test.TestTrue(TEXT("Simultaneous completions are deferred"),
			FHfsmRuntime::Step(Instance, 0).Transition == FHfsmLimits::InvalidId);
		const FHfsmResult Result = FHfsmRuntime::Step(Instance, 0);
		Test.TestTrue(TEXT("One transition finds its shallowest completion that passes its guard"),
			Result.Transition == 0 && Result.ActiveLeaf == FHost::Other && Result.CompletingState == Expected);
		Test.TestTrue(TEXT("All completed tasks exit cleanly"),
			FHfsmRuntime::Stop(Instance).Status == EHfsmStatus::Idle && Host.IsClean());
	}
}

bool FHfsmCompletionTest::RunTest(const FString&)
{
	FHfsmCompletionCases::RunPolicy(*this, EHfsmCompletionPolicy::All);
	FHfsmCompletionCases::RunPolicy(*this, EHfsmCompletionPolicy::Any);
	FHfsmCompletionCases::RunSignalExpiration(*this);
	FHfsmCompletionCases::RunMultipleSignals(*this);
	return true;
}
}

#endif
