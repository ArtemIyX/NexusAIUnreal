#include "HfsmTestHost.h"

#include "Misc/AutomationTest.h"

#include <algorithm>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::HFSM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHfsmTransitionTest, "NexusAI.HFSM.Transitions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

class FHfsmTransitionCases
{
public:
	static void RunRanking(FAutomationTestBase& Test);
	static void RunPathChanges(FAutomationTestBase& Test);
	static void RunTransitionFreePath(FAutomationTestBase& Test);

private:
	static bool RejectGuard(const void* Context, const FHfsmGuardArgs& Args) noexcept;
	static bool CheckSnapshot(const void* Context, const FHfsmGuardArgs& Args) noexcept;
	static void ExpectWinner(FAutomationTestBase& Test, const TCHAR* Label,
		std::span<const FHfsmTransition> Transitions, FHfsmTransitionId Expected);
};

bool FHfsmTransitionCases::RejectGuard(const void*, const FHfsmGuardArgs&) noexcept
{
	return false;
}

bool FHfsmTransitionCases::CheckSnapshot(const void*, const FHfsmGuardArgs& Args) noexcept
{
	return Args.Source == FHfsmTestHost::Root && Args.Target == FHfsmTestHost::Other
		&& Args.CompletingState == FHfsmLimits::InvalidId && Args.Events == FHfsmTestHost::Wake;
}

void FHfsmTransitionCases::ExpectWinner(FAutomationTestBase& Test, const TCHAR* Label,
	const std::span<const FHfsmTransition> Transitions, const FHfsmTransitionId Expected)
{
	using FHost = FHfsmTestHost;
	constexpr std::array<FHfsmGuard, 2> Guards{RejectGuard, CheckSnapshot};
	FHfsmProgram Program;
	if (!Test.TestTrue(TEXT("Program prepares"),
			Program.Prepare(FHost::MakeProgram(Transitions, Guards)).Error == EHfsmValidationError::None))
	{
		return;
	}
	FHost Host;
	FHfsmInstance Instance{Program.GetRequiredBindingCount()};
	if (!Test.TestTrue(
			TEXT("Start enters leaf"), FHfsmRuntime::Start(Program, Instance, &Host).ActiveLeaf == FHost::Leaf))
	{
		return;
	}
	const FHfsmResult Step = FHfsmRuntime::Step(Instance, FHost::Wake);
	Test.TestTrue(Label, Step.Transition == Expected && Step.ActiveLeaf == FHost::Other);
	Test.TestTrue(
		TEXT("Winner can be cleaned up"), FHfsmRuntime::Stop(Instance).Status == EHfsmStatus::Idle && Host.IsClean());
}

void FHfsmTransitionCases::RunRanking(FAutomationTestBase& Test)
{
	using FHost = FHfsmTestHost;
	constexpr FHfsmPriority HighPriority = 5;
	constexpr FHfsmPriority LowPriority = 2;
	constexpr EHfsmTrigger Event = EHfsmTrigger::Event;
	std::array<FHfsmTransition, 3> Transitions{{
		{FHost::Root, FHost::Other, Event, FHost::Wake, FHfsmLimits::InvalidId, LowPriority},
		{FHost::Leaf, FHost::Other, Event, FHost::Wake, FHfsmLimits::InvalidId, HighPriority},
		{FHost::Root, FHost::Other, Event, FHost::Wake, FHfsmLimits::InvalidId, LowPriority},
	}};
	ExpectWinner(Test, TEXT("Higher priority beats shallower source"), Transitions, 1);

	Transitions[1].Priority = LowPriority;
	std::swap(Transitions[0], Transitions[1]);
	ExpectWinner(Test, TEXT("Shallower source beats earlier declaration at equal priority"), Transitions, 1);
	Transitions[1].Guard = 1;
	ExpectWinner(Test, TEXT("Declaration order decides equal depth and priority"), Transitions, 1);
	Transitions[1].Guard = 0;
	Transitions[2].Guard = 1;
	ExpectWinner(Test, TEXT("False guard falls through and next guard receives the current snapshot"), Transitions, 2);
}

void FHfsmTransitionCases::RunPathChanges(FAutomationTestBase& Test)
{
	using FHost = FHfsmTestHost;
	constexpr EHfsmTrigger Event = EHfsmTrigger::Event;
	constexpr std::array<FHfsmTransition, 4> Transitions{{
		{FHost::Leaf, FHost::Leaf, Event, FHost::Wake},
		{FHost::Leaf, FHost::Branch, Event, FHost::Alternate},
		{FHost::Leaf, FHost::Other, Event, FHost::Interrupt},
		{FHost::Other, FHost::Leaf, Event, FHost::Interrupt},
	}};
	FHfsmProgram Program;
	if (!Test.TestTrue(TEXT("Program prepares"),
			Program.Prepare(FHost::MakeProgram(Transitions)).Error == EHfsmValidationError::None))
	{
		return;
	}
	FHost Host;
	FHfsmInstance Instance{Program.GetRequiredBindingCount()};
	if (!Test.TestTrue(
			TEXT("Start enters leaf"), FHfsmRuntime::Start(Program, Instance, &Host).ActiveLeaf == FHost::Leaf))
	{
		return;
	}
	Host.Trace.clear();
	const FHfsmResult Self = FHfsmRuntime::Step(Instance, FHost::Wake);
	constexpr EHfsmExitReason Transition = EHfsmExitReason::Transition;
	constexpr std::array<FHfsmTraceEntry, 4> SelfPrefix{{
		{FHost::Exited, FHost::Leaf, FHost::SecondLeafBinding, FHost::Wake, Transition},
		{FHost::Exited, FHost::Leaf, FHost::LeafBinding, FHost::Wake, Transition},
		{FHost::Entered, FHost::Leaf, FHost::LeafBinding, FHost::Wake},
		{FHost::Entered, FHost::Leaf, FHost::SecondLeafBinding, FHost::Wake},
	}};
	Test.TestTrue(TEXT("Self transition re-enters only the leaf before ticking"),
		Self.Transition == 0 && Self.ActiveLeaf == FHost::Leaf && Host.Trace.size() == 8
			&& std::equal(SelfPrefix.begin(), SelfPrefix.end(), Host.Trace.begin()));

	Host.Trace.clear();
	const FHfsmResult Ancestor = FHfsmRuntime::Step(Instance, FHost::Alternate);
	constexpr std::array<FHfsmTraceEntry, 6> AncestorPrefix{{
		{FHost::Exited, FHost::Leaf, FHost::SecondLeafBinding, FHost::Alternate, Transition},
		{FHost::Exited, FHost::Leaf, FHost::LeafBinding, FHost::Alternate, Transition},
		{FHost::Exited, FHost::Branch, FHost::BranchBinding, FHost::Alternate, Transition},
		{FHost::Entered, FHost::Branch, FHost::BranchBinding, FHost::Alternate},
		{FHost::Entered, FHost::Leaf, FHost::LeafBinding, FHost::Alternate},
		{FHost::Entered, FHost::Leaf, FHost::SecondLeafBinding, FHost::Alternate},
	}};
	Test.TestTrue(TEXT("Explicit active ancestor re-enters branch and initial leaf while retaining root"),
		Ancestor.Transition == 1 && Ancestor.ActiveLeaf == FHost::Leaf && Host.Trace.size() == 10
			&& std::equal(AncestorPrefix.begin(), AncestorPrefix.end(), Host.Trace.begin()));

	Host.Trace.clear();
	const FHfsmResult Cross = FHfsmRuntime::Step(Instance, FHost::Interrupt);
	constexpr std::array<FHfsmTraceEntry, 6> CrossTrace{{
		{FHost::Exited, FHost::Leaf, FHost::SecondLeafBinding, FHost::Interrupt, Transition},
		{FHost::Exited, FHost::Leaf, FHost::LeafBinding, FHost::Interrupt, Transition},
		{FHost::Exited, FHost::Branch, FHost::BranchBinding, FHost::Interrupt, Transition},
		{FHost::Entered, FHost::Other, FHost::OtherBinding, FHost::Interrupt},
		{FHost::Ticked, FHost::Root, FHost::RootBinding, FHost::Interrupt},
		{FHost::Ticked, FHost::Other, FHost::OtherBinding, FHost::Interrupt},
	}};
	Test.TestTrue(TEXT("Cross-branch transition retains root and applies only one transition on the event"),
		Cross.Transition == 2 && Cross.ActiveLeaf == FHost::Other && std::ranges::equal(Host.Trace, CrossTrace));
	Test.TestTrue(TEXT("Cross-branch instance stops cleanly"),
		FHfsmRuntime::Stop(Instance).Status == EHfsmStatus::Idle && Host.IsClean());
}

void FHfsmTransitionCases::RunTransitionFreePath(FAutomationTestBase& Test)
{
	using FHost = FHfsmTestHost;
	constexpr std::array<FHfsmTransition, 1> Transitions{{
		{FHost::Branch, FHost::Other, EHfsmTrigger::Event, FHost::Wake},
	}};
	FHfsmProgram Program;
	if (!Test.TestTrue(TEXT("One-branch transition program prepares"),
			Program.Prepare(FHost::MakeProgram(Transitions)).Error == EHfsmValidationError::None))
	{
		return;
	}

	FHost Host;
	FHfsmInstance Instance{Program.GetRequiredBindingCount()};
	for (const int Pass : {1, 2})
	{
		Test.TestTrue(FString::Printf(TEXT("Pass %d starts on the branch with a transition"), Pass),
			FHfsmRuntime::Start(Program, Instance, &Host).ActiveLeaf == FHost::Leaf);
		const FHfsmResult Moved = FHfsmRuntime::Step(Instance, FHost::Wake);
		Test.TestTrue(TEXT("Leaf still evaluates its ancestor's transition"),
			Moved.Transition == 0 && Moved.ActiveLeaf == FHost::Other);
		Host.Trace.clear();
		const FHfsmResult Stayed = FHfsmRuntime::Step(Instance, FHost::Wake);
		constexpr std::array<FHfsmTraceEntry, 2> Ticks{{
			{FHost::Ticked, FHost::Root, FHost::RootBinding, FHost::Wake},
			{FHost::Ticked, FHost::Other, FHost::OtherBinding, FHost::Wake},
		}};
		Test.TestTrue(TEXT("Transition-free path still ticks its active tasks in order"),
			Stayed.Transition == FHfsmLimits::InvalidId && Stayed.ActiveLeaf == FHost::Other
				&& std::ranges::equal(Host.Trace, Ticks));
		Test.TestTrue(TEXT("Transition-free path stops cleanly"),
			FHfsmRuntime::Stop(Instance).Status == EHfsmStatus::Idle && Host.IsClean());
	}
}

bool FHfsmTransitionTest::RunTest(const FString&)
{
	FHfsmTransitionCases::RunRanking(*this);
	FHfsmTransitionCases::RunPathChanges(*this);
	FHfsmTransitionCases::RunTransitionFreePath(*this);
	return true;
}
}

#endif
