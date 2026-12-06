#include "Htn/HtnDomain.h"
#include "Misc/AutomationTest.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::HTN::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHtnDomainTest, "NexusAI.HTN.Preparation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

class FHtnDomainCases
{
public:
	static void RunTables(FAutomationTestBase& Test);
	static void RunMasks(FAutomationTestBase& Test);
	static void RunGraph(FAutomationTestBase& Test);
	static void RunDepth(FAutomationTestBase& Test);
	static void RunImmutable(FAutomationTestBase& Test);

private:
	using EError = EHtnValidationError;
	using ETable = EHtnDomainTable;

	static constexpr FHtnFactMask Declared = 1;
	static constexpr FHtnFactMask Undeclared = 2;
	static constexpr FHtnOperatorId Operator = 10;
	static constexpr FHtnTaskRef Primitive{EHtnTaskKind::Primitive, 0};

	static void Reject(FAutomationTestBase& Test, const TCHAR* Label, const FHtnDomainDefinition& Definition,
		const FHtnDiagnostic& Expected);
};

void FHtnDomainCases::Reject(FAutomationTestBase& Test, const TCHAR* Label, const FHtnDomainDefinition& Definition,
	const FHtnDiagnostic& Expected)
{
	FHtnDomain Domain;
	const FHtnDiagnostic Diagnostic = Domain.Prepare(Definition);
	Test.TestEqual(FString::Printf(TEXT("%s error"), Label), static_cast<std::uint8_t>(Diagnostic.Error),
		static_cast<std::uint8_t>(Expected.Error));
	Test.TestEqual(FString::Printf(TEXT("%s table"), Label), static_cast<std::uint8_t>(Diagnostic.Table),
		static_cast<std::uint8_t>(Expected.Table));
	Test.TestEqual(FString::Printf(TEXT("%s index"), Label), Diagnostic.Index, Expected.Index);
	Test.TestTrue(TEXT("Preparation failure publishes no tables"),
		!Domain.IsPrepared() && Domain.GetPrimitives().empty() && Domain.GetCompounds().empty()
			&& Domain.GetMethods().empty() && Domain.GetSubtasks().empty() && Domain.GetRankedMethods().empty());
}

void FHtnDomainCases::RunTables(FAutomationTestBase& Test)
{
	constexpr std::array<FHtnPrimitive, 1> Primitives{{{{}, {}, Operator}}};
	std::array<FHtnCompound, 2> Compounds{{{0, 1}, {1, 1}}};
	std::array<FHtnMethod, 2> Methods{{{{}, 0, 0, 1}, {{}, 0, 1, 0}}};
	std::array<FHtnTaskRef, 1> Subtasks{Primitive};
	const FHtnDomainDefinition Definition{0, Primitives, Compounds, Methods, Subtasks};

	Subtasks[0].Kind = static_cast<EHtnTaskKind>(255);
	Reject(Test, TEXT("Unknown task tag"), Definition, {EError::InvalidTaskKind, ETable::Subtasks, 0});
	Subtasks[0] = {EHtnTaskKind::Primitive, 1};
	Reject(Test, TEXT("Invalid primitive index"), Definition, {EError::InvalidTaskIndex, ETable::Subtasks, 0});
	Subtasks[0] = {EHtnTaskKind::Compound, 2};
	Reject(Test, TEXT("Invalid compound index"), Definition, {EError::InvalidTaskIndex, ETable::Subtasks, 0});
	Subtasks[0] = Primitive;

	Compounds[1] = {1, 0};
	Reject(Test, TEXT("Empty compound range"), Definition, {EError::EmptyMethodRange, ETable::Compounds, 1});
	Compounds[1] = {1, InvalidHtnIndex};
	Reject(Test, TEXT("Overflowing compound range"), Definition, {EError::InvalidRange, ETable::Compounds, 1});
	Compounds[1] = {0, 1};
	Reject(Test, TEXT("Overlapping method ownership"), Definition,
		{EError::OverlappingMethodOwnership, ETable::Methods, 0});
	Compounds[1] = {1, 1};
	FHtnDomainDefinition MissingOwner = Definition;
	MissingOwner.Compounds = std::span{Compounds}.first(1);
	Reject(Test, TEXT("Unowned method"), MissingOwner, {EError::UnownedMethod, ETable::Methods, 1});

	Methods[1].SubtaskCount = InvalidHtnIndex;
	Reject(Test, TEXT("Overflowing subtask range"), Definition, {EError::InvalidRange, ETable::Methods, 1});
	Methods[1].SubtaskCount = 0;
	Methods[1].FirstSubtask = 2;
	Reject(
		Test, TEXT("Empty subtask range starts beyond table"), Definition, {EError::InvalidRange, ETable::Methods, 1});
}

void FHtnDomainCases::RunMasks(FAutomationTestBase& Test)
{
	std::array<FHtnPrimitive, 1> Primitives{{{{Declared, Declared}, {}, Operator}}};
	std::array<FHtnMethod, 1> Methods{};
	constexpr std::array<FHtnCompound, 1> Compounds{{{0, 1}}};
	const FHtnDomainDefinition Definition{Declared, Primitives, Compounds, Methods, {}};

	Reject(Test, TEXT("Contradictory primitive condition"), Definition,
		{EError::ContradictoryCondition, ETable::Primitives, 0});
	Primitives[0].Condition = {Undeclared, 0};
	Reject(Test, TEXT("Undeclared primitive condition"), Definition, {EError::UndeclaredFact, ETable::Primitives, 0});
	Primitives[0].Condition = {};
	Primitives[0].Effects = {Declared, Declared};
	Reject(Test, TEXT("Overlapping effects"), Definition, {EError::OverlappingEffects, ETable::Primitives, 0});
	Primitives[0].Effects = {0, Undeclared};
	Reject(Test, TEXT("Undeclared effect"), Definition, {EError::UndeclaredFact, ETable::Primitives, 0});
	Primitives[0].Effects = {};
	Primitives[0].OperatorId = InvalidHtnIndex;
	Reject(Test, TEXT("Reserved operator ID"), Definition, {EError::InvalidOperatorId, ETable::Primitives, 0});
	Primitives[0].OperatorId = Operator;
	Methods[0].Condition = {Declared, Declared};
	Reject(
		Test, TEXT("Contradictory method condition"), Definition, {EError::ContradictoryCondition, ETable::Methods, 0});
	Methods[0].Condition = {0, Undeclared};
	Reject(Test, TEXT("Undeclared method condition"), Definition, {EError::UndeclaredFact, ETable::Methods, 0});
}

void FHtnDomainCases::RunGraph(FAutomationTestBase& Test)
{
	constexpr std::array<FHtnPrimitive, 1> Primitives{{{{}, {}, Operator}}};
	constexpr std::array<FHtnCompound, 3> Compounds{{{0, 1}, {1, 1}, {2, 1}}};
	constexpr std::array<FHtnMethod, 3> Methods{{{{}, 0, 0, 1}, {{}, 0, 0, 1}, {{}, 0, 1, 1}}};
	std::array<FHtnTaskRef, 2> Subtasks{{{EHtnTaskKind::Compound, 2}, Primitive}};
	const FHtnDomainDefinition Definition{0, Primitives, Compounds, Methods, Subtasks};

	FHtnDomain Dag;
	Test.TestTrue(TEXT("Two compounds can share a compound subtask"),
		Dag.Prepare(Definition).Error == EError::None && Dag.GetMaxDepth() == 3);

	Subtasks[1] = {EHtnTaskKind::Compound, 1};
	Reject(Test, TEXT("Indirect recursion"), Definition, {EError::RecursiveCompound, ETable::Subtasks, 0});
	Subtasks[0] = Primitive;
	Subtasks[1] = {EHtnTaskKind::Compound, 2};
	Reject(Test, TEXT("Disconnected self recursion"), Definition, {EError::RecursiveCompound, ETable::Subtasks, 1});
}

void FHtnDomainCases::RunDepth(FAutomationTestBase& Test)
{
	constexpr std::array<FHtnPrimitive, 1> Primitives{{{{}, {}, Operator}}};
	std::array<FHtnCompound, HtnHardMaxDepth> Compounds{};
	std::array<FHtnMethod, HtnHardMaxDepth> Methods{};
	std::array<FHtnTaskRef, HtnHardMaxDepth> Subtasks{};
	for (FHtnTaskId Id = 0; Id < HtnHardMaxDepth; ++Id)
	{
		Compounds[Id] = {Id, 1};
		Methods[Id] = {{}, 0, Id, 1};
		// Backward edges force depth calculation across already visited nodes.
		Subtasks[Id] = Id == 0 ? Primitive : FHtnTaskRef{EHtnTaskKind::Compound, Id - 1};
	}

	constexpr FHtnDepth BoundaryCompounds = HtnHardMaxDepth - 1;
	const FHtnDomainDefinition Boundary{0, Primitives, std::span{Compounds}.first(BoundaryCompounds),
		std::span{Methods}.first(BoundaryCompounds), std::span{Subtasks}.first(BoundaryCompounds)};
	FHtnDomain Domain;
	Test.TestTrue(TEXT("Structural depth exactly at the cap is allowed"),
		Domain.Prepare(Boundary).Error == EError::None && Domain.GetMaxDepth() == HtnHardMaxDepth);
	Reject(Test, TEXT("Structural depth one over the cap"), {0, Primitives, Compounds, Methods, Subtasks},
		{EError::DepthExceeded, ETable::Compounds, BoundaryCompounds});
}

void FHtnDomainCases::RunImmutable(FAutomationTestBase& Test)
{
	std::array<FHtnPrimitive, 1> Primitives{{{{}, {}, Operator}}};
	std::array<FHtnCompound, 1> Compounds{{{0, 3}}};
	std::array<FHtnMethod, 3> Methods{{{{}, -1, 0, 1}, {{}, 2, 1, 0}, {{}, 2, 1, 0}}};
	std::array<FHtnTaskRef, 1> Subtasks{Primitive};
	const FHtnDomainDefinition Definition{0, Primitives, Compounds, Methods, Subtasks};
	FHtnDomain Domain;
	Primitives[0].OperatorId = InvalidHtnIndex;
	Test.TestTrue(TEXT("Invalid definition is rejected without sealing the domain"),
		Domain.Prepare(Definition).Error == EError::InvalidOperatorId && !Domain.IsPrepared());
	Primitives[0].OperatorId = Operator;
	if (!Test.TestTrue(TEXT("Valid definition can be prepared after rejection"),
			Domain.Prepare(Definition).Error == EError::None && Domain.IsPrepared()))
	{
		return;
	}
	Primitives[0].OperatorId = 0;
	Compounds[0].MethodCount = 0;
	Methods[0].Priority = 9;
	Subtasks[0].Index = InvalidHtnIndex;
	Test.TestTrue(TEXT("Preparation owns copies of all four authored tables"),
		Domain.GetPrimitives()[0].OperatorId == Operator && Domain.GetCompounds()[0].MethodCount == 3
			&& Domain.GetMethods()[0].Priority == -1 && Domain.GetSubtasks()[0].Index == 0
			&& Domain.IsValidTask(Primitive));
	const std::span<const FHtnMethodId> Ranked = Domain.GetRankedMethods();
	Test.TestTrue(TEXT("Descending priority preserves declaration order for equal priorities"),
		Ranked.size() == 3 && Ranked[0] == 1 && Ranked[1] == 2 && Ranked[2] == 0);
	Test.TestTrue(
		TEXT("Successful domain is prepared once"), Domain.Prepare(Definition).Error == EError::AlreadyPrepared
														&& Domain.GetPrimitives()[0].OperatorId == Operator);
}

bool FHtnDomainTest::RunTest(const FString&)
{
	FHtnDomainCases::RunTables(*this);
	FHtnDomainCases::RunMasks(*this);
	FHtnDomainCases::RunGraph(*this);
	FHtnDomainCases::RunDepth(*this);
	FHtnDomainCases::RunImmutable(*this);
	return true;
}
}

#endif
