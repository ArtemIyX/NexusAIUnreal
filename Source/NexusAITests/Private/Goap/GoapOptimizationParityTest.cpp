#include "GoapReferenceSearch.h"

#include "Benchmark/GoapBenchmarkFixture.h"
#include "GoapTestAssertions.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::GOAP::Tests
{
class FGoapParityFixture
{
public:
	static void Compare(FAutomationTestBase& Test, const FGoapRequest& Request, FGoapWorkspace& Workspace,
		std::size_t OutputSize = FGoapLimits::MaxSupportedDepth);
	static void CompareGeneratedDomains(FAutomationTestBase& Test, FGoapWorkspace& Workspace);
	static void CompareVectorTail(FAutomationTestBase& Test, FGoapWorkspace& Workspace);
	static void CompareEquivalentActions(FAutomationTestBase& Test, FGoapWorkspace& Workspace);
	static void CompareFixedHighFacts(FAutomationTestBase& Test, FGoapWorkspace& Workspace);
	static void CompareTransitionLimits(FAutomationTestBase& Test, FGoapRequest Request, FGoapWorkspace& Workspace);

private:
	static constexpr std::size_t WideActions = 67;
	static constexpr std::size_t NarrowActions = 11;
	static constexpr std::size_t FactCount = 5;
	using FFacts = std::array<FGoapFactMask, FactCount>;
	using FActions = std::array<FGoapAction, WideActions>;

	static void Populate(FActions& Actions, const FFacts& Facts, std::size_t Variant);
};

void FGoapParityFixture::Compare(
	FAutomationTestBase& Test, const FGoapRequest& Request, FGoapWorkspace& Workspace, const std::size_t OutputSize)
{
	using FOutput = std::array<FGoapActionId, FGoapLimits::MaxSupportedDepth>;
	FOutput ExpectedOutput{};
	for (std::size_t Index = 0; Index < ExpectedOutput.size(); ++Index)
	{
		ExpectedOutput[Index] = FGoapTestAssertions::Unwritten + static_cast<FGoapActionId>(Index);
	}
	FOutput ActualOutput = ExpectedOutput;
	const FGoapResult Expected =
		FGoapReferenceSearch::Plan(Request, std::span<FGoapActionId>{ExpectedOutput}.first(OutputSize));
	const FGoapResult Actual =
		FGoapPlanner::Plan(Request, Workspace, std::span<FGoapActionId>{ActualOutput}.first(OutputSize));
	FGoapTestAssertions::ExpectSameResult(Test, Actual, Expected);
	Test.TestEqual(TEXT("Validation reason"), static_cast<int>(Actual.ValidationReason),
		static_cast<int>(Expected.ValidationReason));
	Test.TestEqual(TEXT("Invalid action index"), Actual.InvalidActionIndex, Expected.InvalidActionIndex);
	Test.TestTrue(TEXT("Entire output buffer matches reference"), ActualOutput == ExpectedOutput);
}

void FGoapParityFixture::Populate(FActions& Actions, const FFacts& Facts, const std::size_t Variant)
{
	for (std::size_t Index = 0; Index < Actions.size(); ++Index)
	{
		const FGoapFactMask Required = Facts[(Index + Variant) % FactCount];
		const FGoapFactMask Other = Facts[(Index / FactCount + Index + Variant + 1) % FactCount];
		const FGoapFactMask Affected = Facts[(Index / FactCount + Variant * 3) % FactCount];
		const FGoapCondition Precondition{Index % 3 == 0 ? 0 : Required, Other & ~Required};
		const FGoapEffect Effect{Index % 2 == 0 ? Affected : 0, Index % 2 == 0 ? 0 : Affected};
		const FGoapActionCost Cost = Variant % 2 == 0 ? 1 : static_cast<FGoapActionCost>(1 + Index % 5);
		Actions[Index] = {static_cast<FGoapActionId>(Index), Precondition, Effect, Cost};
	}
}

void FGoapParityFixture::CompareGeneratedDomains(FAutomationTestBase& Test, FGoapWorkspace& Workspace)
{
	constexpr std::size_t DomainCount = 24;
	constexpr FGoapFactMask HighestBit = FGoapFactMask{1} << 63;
	for (std::size_t Variant = 0; Variant < DomainCount; ++Variant)
	{
		const FFacts Facts{1, 2, 4, 8, Variant % 3 == 0 ? HighestBit : 16};
		FActions Actions{};
		Populate(Actions, Facts, Variant);
		const FGoapFactMask Allowed = Facts[0] | Facts[1] | Facts[2] | Facts[3] | Facts[4];
		const std::size_t Count = Variant % 3 == 1 ? NarrowActions : WideActions;
		const std::span<const FGoapAction> View = std::span<const FGoapAction>{Actions}.first(Count);
		const FGoapFactMask Start = Facts[Variant % FactCount];
		const FGoapCondition Goal{Facts[(Variant + 2) % FactCount], Facts[(Variant + 4) % FactCount]};
		const FGoapRequest Request{
			Allowed, Start, Goal, View, {4 + Variant % 3, 16 + Variant % 4 * 16, 2 + Variant % 9}};
		Compare(Test, Request, Workspace);
		Compare(Test, Request, Workspace, 1);
	}
}

void FGoapParityFixture::CompareVectorTail(FAutomationTestBase& Test, FGoapWorkspace& Workspace)
{
	constexpr FGoapFactMask Start = FGoapFactMask{1} << 63;
	constexpr FGoapFactMask Absent = FGoapFactMask{1} << 62;
	constexpr FGoapFactMask Goal = 16;
	constexpr std::array<FGoapFactMask, 6> Route{Start, 1, 2, 4, 8, Goal};
	constexpr std::array<std::size_t, 5> ActionIndices{0, 63, 64, 65, 66};
	FActions Actions{};
	for (std::size_t Index = 0; Index < Actions.size(); ++Index)
	{
		Actions[Index] = {static_cast<FGoapActionId>(Index), {Absent, 0}, {}, 1};
	}
	for (std::size_t Step = 0; Step < ActionIndices.size(); ++Step)
	{
		FGoapAction& Action = Actions[ActionIndices[Step]];
		Action.Precondition = {Route[Step], Route[Step + 1]};
		Action.Effect = {Route[Step + 1], Route[Step]};
	}
	const FGoapRequest Request{Start | Absent | 31, Start, {Goal, Start}, Actions, {5, 32, 5}};
	Compare(Test, Request, Workspace);
	Compare(Test, Request, Workspace, 4);
}

void FGoapParityFixture::CompareEquivalentActions(FAutomationTestBase& Test, FGoapWorkspace& Workspace)
{
	constexpr FGoapFactMask Start = FGoapFactMask{1} << 63;
	constexpr FGoapFactMask Unreachable = FGoapFactMask{1} << 62;
	constexpr std::size_t FirstAffordable = 3;
	constexpr std::size_t TightBudget = 16;
	constexpr std::array<std::size_t, 3> ExpensiveIndices{0, 2, FirstAffordable + TightBudget};
	FActions Actions{};
	for (std::size_t Index = 0; Index < Actions.size(); ++Index)
	{
		Actions[Index] = {static_cast<FGoapActionId>(Index), {Start, Unreachable}, {}, 1};
	}
	for (const std::size_t Index : ExpensiveIndices)
	{
		Actions[Index].Effect = {1, Start};
		Actions[Index].Cost = 2;
	}
	for (std::size_t Index = 0; Index < TightBudget; ++Index)
	{
		Actions[FirstAffordable + Index].Effect = {static_cast<FGoapFactMask>(Index + 1), Start};
	}
	Actions[WideActions - 1].Effect = Actions[FirstAffordable].Effect;

	FGoapRequest Request{Start | Unreachable | 31, Start, {Unreachable, 0}, Actions, {4, TightBudget, 1}};
	Compare(Test, Request, Workspace);
	std::array<FGoapActionId, 1> Output{};
	const FGoapResult Limited = FGoapPlanner::Plan(Request, Workspace, Output);
	FGoapTestAssertions::ExpectStatus(Test, Limited, EGoapStatus::NodeBudgetExceeded);
	Test.TestEqual(
		TEXT("Only prunes before the budget stop count"), Limited.Counters.CostPrunedTransitions, std::size_t{2});

	Request.Goal = {1, Start};
	Request.Limits.NodeBudget = 32;
	Compare(Test, Request, Workspace);
	const FGoapResult Affordable = FGoapPlanner::Plan(Request, Workspace, Output);
	Test.TestEqual(
		TEXT("All expensive equivalents counted"), Affordable.Counters.CostPrunedTransitions, ExpensiveIndices.size());
	Test.TestEqual(
		TEXT("Earliest affordable equivalent wins"), Output.front(), static_cast<FGoapActionId>(FirstAffordable));

	Request.Limits.MaxCost = 2;
	Compare(Test, Request, Workspace);
	Compare(Test, Request, Workspace, 0);
	const FGoapResult Mixed = FGoapPlanner::Plan(Request, Workspace, Output);
	Test.TestEqual(TEXT("Cheaper action still replaces an earlier record"), Mixed.TotalCost, FGoapPlanCost{1});
	Test.TestEqual(TEXT("Cheaper action ID is retained"), Output.front(), static_cast<FGoapActionId>(FirstAffordable));
}

void FGoapParityFixture::CompareTransitionLimits(
	FAutomationTestBase& Test, FGoapRequest Request, FGoapWorkspace& Workspace)
{
	FActions Actions{};
	Test.TestEqual(TEXT("Wide transition fixture size"), Request.Actions.size(), Actions.size());
	if (Request.Actions.size() != Actions.size())
	{
		return;
	}
	for (std::size_t Index = 0; Index < Actions.size(); ++Index)
	{
		Actions[Index] = Request.Actions[Index];
		// Interleave equal-cost alternatives with an effect-equivalent but more expensive action.
		if (Index % 3 == 0)
		{
			++Actions[Index].Cost;
		}
	}
	Request.Actions = Actions;
	constexpr std::array<FGoapPlanCost, 3> Ceilings{1, 3, 7};
	constexpr std::array<std::size_t, 2> Budgets{16, 64};
	for (const FGoapPlanCost Ceiling : Ceilings)
	{
		Request.Limits.MaxCost = Ceiling;
		for (const std::size_t Budget : Budgets)
		{
			Request.Limits.NodeBudget = Budget;
			Compare(Test, Request, Workspace);
		}
	}

	Request.Goal = {Actions[0].Effect.SetMask | Actions[1].Effect.SetMask, 0};
	Request.InitialState |= Actions[2].Effect.SetMask;
	Request.Limits.MaxCost = Ceilings.back();
	Request.Limits.NodeBudget = FGoapLimits::DefaultNodeBudget;
	Compare(Test, Request, Workspace);
	Compare(Test, Request, Workspace, 1);
}

void FGoapParityFixture::CompareFixedHighFacts(FAutomationTestBase& Test, FGoapWorkspace& Workspace)
{
	constexpr FGoapFactMask Step = FGoapFactMask{1} << 9;
	constexpr FGoapFactMask Done = 1;
	constexpr FGoapFactMask Context = FGoapFactMask{1} << 63;
	constexpr FGoapFactMask Alternate = FGoapFactMask{1} << 48;
	std::array<FGoapAction, 3> Actions{{
		{0, {Context, 0}, {Step, 0}, 1},
		{1, {Context, 0}, {Step, 0}, 1},
		{2, {Step, Alternate}, {Done, 0}, 1},
	}};
	FGoapRequest Request{Step | Done | Context | Alternate, Context, {Done | Context, Alternate}, Actions, {2, 16, 2}};
	Compare(Test, Request, Workspace);
	Compare(Test, Request, Workspace, 1);

	FGoapWorkspace TightWorkspace{16};
	Compare(Test, Request, TightWorkspace);

	// Both routes share the low bits and depth. Only the high-bit-changing route can reach the goal.
	Request.InitialState |= Alternate;
	Actions[1].Effect.ClearMask = Alternate;
	Compare(Test, Request, Workspace);
	Request.InitialState = Context;
	Request.Goal = {Done | Context | Alternate, 0};
	Actions[1].Effect = {Step | Alternate, 0};
	Actions[2].Precondition = {Step | Alternate, 0};
	Compare(Test, Request, Workspace);

	Actions[1].Effect = {Step, 0};
	Actions[2].Precondition = {Step, Alternate};
	Request.Goal = {Done | Context, Alternate};
	Compare(Test, Request, Workspace);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGoapOptimizationParityTest, "NexusAI.GOAP.OptimizationParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGoapOptimizationParityTest::RunTest(const FString&)
{
	const FGoapBenchmarkFixture Benchmark;
	FGoapWorkspace Workspace{FGoapLimits::MaxSupportedNodes};
	for (const FGoapBenchmarkCase& Case : Benchmark.MakeCases())
	{
		FGoapParityFixture::Compare(*this, Case.Request, Workspace);
		const FStringView Name{Case.Name};
		if (Name == TEXT("FixedContextAlternatives") || Name == TEXT("MutableAlternatives"))
		{
			FGoapParityFixture::CompareTransitionLimits(*this, Case.Request, Workspace);
		}
	}
	FGoapParityFixture::CompareGeneratedDomains(*this, Workspace);
	FGoapParityFixture::CompareVectorTail(*this, Workspace);
	FGoapParityFixture::CompareEquivalentActions(*this, Workspace);
	FGoapParityFixture::CompareFixedHighFacts(*this, Workspace);
	return true;
}
}

#endif
