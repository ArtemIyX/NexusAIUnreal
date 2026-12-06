#include "HfsmTestHost.h"

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::HFSM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHfsmValidationTest, "NexusAI.HFSM.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

class FHfsmValidationCases
{
public:
	static void RunHierarchy(FAutomationTestBase& Test);
	static void RunBindings(FAutomationTestBase& Test);
	static void RunTransitions(FAutomationTestBase& Test);

private:
	using EError = EHfsmValidationError;
	using ETable = EHfsmTable;

	static void Reject(FAutomationTestBase& Test, const TCHAR* Label, const FHfsmProgramDefinition& Definition,
		const FHfsmDiagnostic& Expected);
};

void FHfsmValidationCases::Reject(FAutomationTestBase& Test, const TCHAR* Label,
	const FHfsmProgramDefinition& Definition, const FHfsmDiagnostic& Expected)
{
	FHfsmProgram Program;
	const FHfsmDiagnostic Diagnostic = Program.Prepare(Definition);
	Test.TestEqual(FString::Printf(TEXT("%s error"), Label), static_cast<std::uint32_t>(Diagnostic.Error),
		static_cast<std::uint32_t>(Expected.Error));
	Test.TestEqual(FString::Printf(TEXT("%s table"), Label), static_cast<std::uint32_t>(Diagnostic.Table),
		static_cast<std::uint32_t>(Expected.Table));
	Test.TestEqual(FString::Printf(TEXT("%s index"), Label), Diagnostic.Index, Expected.Index);
	FHfsmTestHost Host;
	FHfsmInstance Instance{FHfsmTestHost::BindingCount};
	const FHfsmResult Start = FHfsmRuntime::Start(Program, Instance, &Host);
	Test.TestTrue(TEXT("A rejected program cannot enter any callbacks"),
		Start.Status == EHfsmStatus::NotPrepared && Instance.GetActivePath().empty() && Host.Trace.empty());
}

void FHfsmValidationCases::RunHierarchy(FAutomationTestBase& Test)
{
	using FHost = FHfsmTestHost;
	std::array<FHfsmState, FHost::StateCount> States = FHost::States;
	FHfsmProgramDefinition Definition = FHost::MakeProgram();
	Definition.States = {};
	Reject(Test, TEXT("Missing root"), Definition, {EError::InvalidRootCount, ETable::States});

	Definition.States = States;
	States[FHost::Other].Parent = FHfsmLimits::InvalidId;
	Reject(Test, TEXT("Multiple roots"), Definition, {EError::InvalidRootCount, ETable::States});
	States[FHost::Other].Parent = static_cast<FHfsmStateId>(States.size());
	Reject(Test, TEXT("Out-of-range parent"), Definition, {EError::InvalidParent, ETable::States, FHost::Other});

	States = FHost::States;
	States[FHost::Branch].Parent = FHost::Leaf;
	States[FHost::Leaf].InitialChild = FHost::Branch;
	States[FHost::Root].InitialChild = FHost::Other;
	Reject(
		Test, TEXT("Disconnected parent cycle"), Definition, {EError::HierarchyCycle, ETable::States, FHost::Branch});

	States = FHost::States;
	States[FHost::Branch].InitialChild = FHost::Other;
	Reject(Test, TEXT("Initial child belongs to another parent"), Definition,
		{EError::InvalidInitialChild, ETable::States, FHost::Branch});
	States[FHost::Branch].InitialChild = FHfsmLimits::InvalidId;
	Reject(Test, TEXT("Composite missing an initial child"), Definition,
		{EError::InvalidInitialChild, ETable::States, FHost::Branch});
	States = FHost::States;
	States[FHost::Other].InitialChild = FHost::Other;
	Reject(Test, TEXT("Leaf declares an initial child"), Definition,
		{EError::InvalidInitialChild, ETable::States, FHost::Other});

	constexpr std::size_t TooDeep = FHfsmLimits::MaxDepth + 1;
	std::array<FHfsmState, TooDeep> Chain{};
	for (std::size_t Index = 1; Index < Chain.size(); ++Index)
	{
		Chain[Index].Parent = static_cast<FHfsmStateId>(Index - 1);
		Chain[Index - 1].InitialChild = static_cast<FHfsmStateId>(Index);
	}
	Chain.back().BindingCount = 1;
	Definition.States = Chain;
	Definition.Bindings = std::span{FHost::Bindings}.first(1);
	Reject(Test, TEXT("Root-to-leaf depth exceeds eight"), Definition,
		{EError::DepthExceeded, ETable::States, static_cast<FHfsmStateId>(Chain.size() - 1)});
}

void FHfsmValidationCases::RunBindings(FAutomationTestBase& Test)
{
	using FHost = FHfsmTestHost;
	std::array<FHfsmState, FHost::StateCount> States = FHost::States;
	std::array<FHfsmTaskBinding, FHost::BindingCount> Bindings = FHost::Bindings;
	FHfsmProgramDefinition Definition = FHost::MakeProgram();
	Definition.States = States;
	Definition.Bindings = Bindings;

	States[FHost::Root].BindingCount = 0;
	Reject(Test, TEXT("Binding slot must belong to a state"), Definition,
		{EError::UnownedBinding, ETable::Bindings, FHost::RootBinding});
	States = FHost::States;
	States[FHost::Other].BindingCount = 0;
	Definition.Bindings = std::span<const FHfsmTaskBinding>{Bindings}.first(FHost::OtherBinding);
	Reject(Test, TEXT("Leaf must own a task"), Definition, {EError::LeafWithoutTasks, ETable::States, FHost::Other});
	Definition.Bindings = Bindings;
	States[FHost::Other].BindingCount = FHfsmLimits::InvalidId;
	Reject(Test, TEXT("Binding range addition must not wrap"), Definition,
		{EError::InvalidBindingRange, ETable::States, FHost::Other});
	States[FHost::Other].BindingCount = 1;
	States[FHost::Other].FirstBinding = FHost::LeafBinding;
	Reject(Test, TEXT("Binding slot cannot belong to two states"), Definition,
		{EError::DuplicateBinding, ETable::Bindings, FHost::LeafBinding});

	States = FHost::States;
	States[FHost::Other].Completion = static_cast<EHfsmCompletionPolicy>(0xff);
	Reject(Test, TEXT("Unknown completion policy"), Definition,
		{EError::InvalidCompletionPolicy, ETable::States, FHost::Other});
	States = FHost::States;

	Bindings[FHost::OtherBinding].Task = FHfsmLimits::InvalidId;
	Reject(Test, TEXT("Missing task ID"), Definition, {EError::InvalidTask, ETable::Bindings, FHost::OtherBinding});
	Bindings = FHost::Bindings;
	std::array<FHfsmTask, 1> Tasks{Definition.Tasks.front()};
	Tasks.front().Tick = nullptr;
	Definition.Tasks = Tasks;
	Reject(Test, TEXT("Missing tick callback"), Definition, {EError::MissingCallback, ETable::Tasks, 0});

	FHfsmProgram Program;
	if (!Test.TestTrue(
			TEXT("Valid program prepares"), Program.Prepare(FHost::MakeProgram()).Error == EHfsmValidationError::None))
	{
		return;
	}
	FHost Host;
	FHfsmInstance Small{FHost::BindingCount - 1};
	Test.TestTrue(TEXT("Insufficient instance storage fails before callbacks"),
		FHfsmRuntime::Start(Program, Small, &Host).Status == EHfsmStatus::InsufficientStorage
			&& Small.GetActivePath().empty() && Host.Trace.empty());
}

void FHfsmValidationCases::RunTransitions(FAutomationTestBase& Test)
{
	using FHost = FHfsmTestHost;
	std::array<FHfsmTransition, 1> Transitions{{{FHost::Leaf, FHost::Other}}};
	FHfsmProgramDefinition Definition = FHost::MakeProgram(Transitions);

	Transitions.front().Source = FHfsmLimits::InvalidId;
	Reject(Test, TEXT("Invalid source"), Definition, {EError::InvalidSource, ETable::Transitions, 0});
	Transitions.front().Source = FHost::Leaf;
	Transitions.front().Target = FHfsmLimits::InvalidId;
	Reject(Test, TEXT("Invalid target"), Definition, {EError::InvalidTarget, ETable::Transitions, 0});
	Transitions.front().Target = FHost::Other;
	Transitions.front().Guard = 0;
	Reject(Test, TEXT("Guard index has no callback slot"), Definition, {EError::InvalidGuard, ETable::Transitions, 0});
	constexpr std::array<FHfsmGuard, 1> Guards{nullptr};
	Definition.Guards = Guards;
	Reject(Test, TEXT("Null guard callback"), Definition, {EError::MissingCallback, ETable::Guards, 0});
	Definition.Guards = {};
	Transitions.front().Guard = FHfsmLimits::InvalidId;
	Transitions.front().EventMask = FHost::Wake;
	Reject(Test, TEXT("Per-step trigger rejects an event mask"), Definition,
		{EError::InvalidEventMask, ETable::Transitions, 0});
	Transitions.front().Trigger = EHfsmTrigger::Event;
	Transitions.front().EventMask = 0;
	Reject(Test, TEXT("Event trigger requires a nonzero mask"), Definition,
		{EError::InvalidEventMask, ETable::Transitions, 0});
	Transitions.front().Trigger = static_cast<EHfsmTrigger>(0xff);
	Reject(Test, TEXT("Unknown trigger"), Definition, {EError::InvalidTrigger, ETable::Transitions, 0});
}

bool FHfsmValidationTest::RunTest(const FString&)
{
	FHfsmValidationCases::RunHierarchy(*this);
	FHfsmValidationCases::RunBindings(*this);
	FHfsmValidationCases::RunTransitions(*this);
	return true;
}
}

#endif
